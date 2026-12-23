#!/usr/bin/env python3
"""iford_tee.py NOR.bin NAND.bin VENDOR-DIR BUILD-DIR: the hand-over to OP-TEE, vendor and openipl.

NOR.bin and NAND.bin are OpenIPC's images for ssc029a, OP-TEE comes from the second. BUILD-DIR
has an ipl.bin built with SOC=ssc029a CONFIG=OPTEE=1. Compares every write to the firewall in
order, OP-TEE in DRAM and the state of the CPU at its first instruction.
"""
import os
import random
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_R0, UC_ARM_REG_R5)  # noqa: E402

import ifado_bootcheck as f  # noqa: E402
import iford_bootcheck as bc  # noqa: E402
from compare import symbols  # noqa: E402
from emu import IMI, reg  # noqa: E402
from iford_builds import DELAY_HEAD, steps  # noqa: E402
from profiles import iford as p  # noqa: E402

CUST, UBOOT, AT = 0x22400000, 0x23E00000, 0x100000
FENCE = {0x11DE, 0x11FF, 0x1671, 0x1679, 0x1202, 0x1618, 0x1619, 0x161A, 0x161D, 0x161E,
         0x1650, 0x1651, 0x1652, 0x1610}
# the DDR step writes these on every chip
DRAM_INIT = {reg(0x1610, n) for n in range(0x80) if n != 0x3D} | {
    reg(b, n) for b in (0x1650, 0x1651, 0x1652) for n in range(0x80) if n != 0x6B}
FUSE = reg(0x101F, 0x30)


def flash(nor, cust, tee):
    def add(recs):
        r = bytearray(f.named(recs, b'UBOOT'))
        r[:6] = b'OPTEE\0'
        struct.pack_into('<II', r, 20, AT, 0x80000)
        return recs + [r]
    f.PNI = bc.PNI
    n = f.parts(nor.ljust(0x1000000, b'\xff'), add)
    n[bc.IPL_ROOM + 0xA000:0x1F000] = cust.ljust(0x7000, b'\xff')
    n[AT:AT + len(tee)] = tee
    return n


def boot(image, sym, nor, entry, fused, seed):
    nor = bytearray(nor)
    nor[:bc.IPL_ROOM] = image.ljust(bc.IPL_ROOM, b'\xff')
    delay = {sym['delay_ticks']: 1} if sym else {IMI + image.index(DELAY_HEAD): 2}
    light = sym['ddr_done'] if sym else {n: a for a, n in steps(image).items()}['late']
    r = random.Random(seed)
    regs = {reg(b, i): r.getrandbits(16) for b in sorted(FENCE - {0x1650, 0x1651, 0x1652, 0x1610})
            for i in range(0x40)}
    regs[FUSE] = 0x200 * fused
    s = p.Soc(image, bond=0x20, dram_mb=512, nor=f.Flash(nor, p.W25Q128, (0, 0, 0), 0), delay=delay,
              regs=regs)
    return s.boot(sym['entry'] if sym else p.ENTRY, light=light, limit=30_000_000,
                  stops={entry + 4: 'OP-TEE', UBOOT: 'U-Boot', CUST: 'IPL_CUST'})


def writes(s):
    return [(a, v) for k, _, a, v in s.log
            if k == 'W' and a >> 24 == 0x1F and a >> 9 & 0x7FFF in FENCE and a not in DRAM_INIT]


def passes(s):
    """The two passes over the firewall: all open, then OP-TEE's fence."""
    w = writes(s)
    a = next((i for i, x in enumerate(w) if x[0] == reg(0x1618, 0x01)), len(w))
    b = next((i for i, x in enumerate(w) if x[0] == reg(0x11DE, 0x30)), len(w))
    return w[a:b], w[b:]


def text(w):
    return ' '.join('%04x.%02x=%x' % (x >> 9 & 0x7FFF, (x & 0x1FF) >> 2, y) for x, y in w)


def compare(v, o):
    (v_open, v_fence), (o_open, o_fence) = passes(v), passes(o)
    why = []
    # the vendor opens before loading: its DMA transfers follow in the first pass
    for name, a, b in (('open', v_open[:len(o_open)], o_open), ('fence', v_fence, o_fence)):
        if a != b:
            k = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
            why.append('%s: write %u of %u and %u: %s / %s' % (
                name, k, len(a), len(b), text(a[k:k + 3]), text(b[k:k + 3])))
    a, b = (dict(writes(s)) for s in (v, o))
    why += ['ends as %s / %s' % (text([(r, a.get(r, -1))]), text([(r, b.get(r, -1))]))
            for r in sorted(set(a) | set(b)) if s_end(a, r) != s_end(b, r)]
    return why, len(o_open) + len(o_fence)


def s_end(w, r):
    # 11DE.34: the vendor sets one bit after each of its DMA transfers
    return None if r == reg(0x11DE, 0x34) else w.get(r)


def main():
    nor, nand = (open(x, 'rb').read() for x in sys.argv[1:3])
    vendor, cust = (open(os.path.join(sys.argv[3], x), 'rb').read()
                    for x in ('ipl-43faf79e.bin', 'cust-ca3e13a9.bin'))
    ours = open(sys.argv[4] + '/ipl.bin', 'rb').read()
    sym = symbols(sys.argv[4] + '/ipl.elf')
    at = nand.index(b'OPTE\1\0\0\0')
    size, _, entry = struct.unpack_from('<III', nand, at + 8)
    tee, bad = nand[at:at + 0x20 + size], 0
    n = flash(nor, cust, tee)
    for fused in (0, 1):
        for seed in range(3):
            v, o = boot(vendor, None, n, entry, fused, seed), boot(ours, sym, n, entry, fused, seed)
            why = [] if (v.err, o.err) == ('OP-TEE', 'OP-TEE') else ['ended %s / %s' % (v.err, o.err)]
            more, n_writes = compare(v, o)
            why += more
            for s in (v, o):
                if bytes(s.u.mem_read(entry, size)) != tee[0x20:]:
                    why.append('OP-TEE in DRAM')
            cpu = [(s.u.reg_read(UC_ARM_REG_CPSR) & 0x1FF, *(s.u.reg_read(UC_ARM_REG_R0 + i) for i in range(4)))
                   for s in (v, o)]
            # OP-TEE starts with mov r5, lr. Unicorn has no Monitor mode and so one lr for both
            # modes that ours writes: what is in r5 there can only be seen in QEMU
            next_at = [v.u.reg_read(UC_ARM_REG_R5),
                       struct.unpack('<I', o.u.mem_read(sym['handoff_entry'], 4))[0]]
            if cpu[0] != cpu[1] or next_at != [CUST, UBOOT]:
                why.append('cpu %s, next %s' % (cpu, next_at))
            bad += bool(why)
            print('fuse %u, seed %u: %u firewall writes, %s' % (fused, seed, n_writes, ', '.join(why) or 'ok'))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

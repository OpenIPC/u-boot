#!/usr/bin/env python3
"""iford_second.py NOR.bin VENDOR-DIR BUILD-DIR [-v]: what the monitors do on the second core.

QEMU has no monitor on that core, so both are run here from DRAM as their loaders left them: the
registers and coprocessor registers they set and the state the next program starts in have to be
the same. BUILD-DIR has a plain ipl.bin and one in FAST_BOOT=3/. NOR.bin is one for ssc029b.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from unicorn import UC_HOOK_CODE, UcError  # noqa: E402
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,  # noqa: E402
                               UC_ARM_REG_SP)
import iford_bootcheck as bc  # noqa: E402
import iford_systems as systems  # noqa: E402
from compare import symbols  # noqa: E402
from emu import IMI, reg  # noqa: E402
from profiles import iford as p  # noqa: E402

MONITOR, MONITOR_END = 0x20000400, 0x20001600
ENTRY = 0x23408000
LOW, HIGH, FLAGS = reg(0x1020, 0x14), reg(0x1020, 0x13), reg(0x1020, 0x15)
MPIDR, SCR, FREQ, SCTLR = (15, 0, 0, 0, 5), (15, 0, 1, 1, 0), (15, 0, 14, 0, 0), (15, 0, 1, 0, 0)
FLAGS_SEEN = 5
# the vendor's second core has no monitor vectors
MVBAR = 15, 0, 12, 0, 1


def installed(image, sym, nor, bond):
    """The machine when the loader enters its monitor."""
    flash = bc.f.Flash(bytearray(nor), p.W25Q128, (0, 0, 0), 0)
    delay = {sym['delay_ticks']: 1} if sym else {IMI + image.index(bc.DELAY_HEAD): 2}
    s = p.Soc(image, bond=bond, dram_mb=256, nor=flash, delay=delay)
    light = sym['ddr_done'] if sym else {n: a for a, n in bc.steps(image).items()}['late']
    s.boot(sym['entry'] if sym else p.ENTRY, stops={MONITOR: 'monitor'}, light=light, limit=40_000_000)
    assert s.err == 'monitor', s.err
    fresh = p.Soc(image, bond=bond, dram_mb=256)
    for at, size in ((0x1F000000, 0x400000), (0x20000000, 0x4000)):
        fresh.u.mem_write(at, bytes(s.u.mem_read(at, size)))
    return fresh


def second(s, flags):
    """Run it as core 1; the go comes when it has looked for it a few times."""
    u, cp, log, looks, end = s.u, {MPIDR: 0x80000001}, [], [0], []
    s.log.clear()
    s.poke(FLAGS, 0xC)

    def look():
        looks[0] += 1
        if looks[0] == FLAGS_SEEN:
            log.append(('ready', s.peek(FLAGS)))
            s.poke(LOW, ENTRY & 0xFFFF)
            s.poke(HIGH, ENTRY >> 16)
            s.poke(FLAGS, flags)

    def code(_u, a, _size, _d):
        if not MONITOR <= a < MONITOR_END:
            end.append(('left to %08x' % a,))
            u.emu_stop()
            return
        if u.reg_read(UC_ARM_REG_CPSR) & 0x20:
            if bytes(u.mem_read(a, 2)) == b'\x20\xbf':
                look()
                u.reg_write(UC_ARM_REG_PC, a + 2 | 1)
            return
        w = struct.unpack('<I', u.mem_read(a, 4))[0]
        r = lambda n: UC_ARM_REG_R0 + n  # noqa: E731
        done = True
        if w & 0x0F000010 == 0x0E000010:
            n = w >> 8 & 15, w >> 21 & 7, w >> 16 & 15, w & 15, w >> 5 & 7
            if n[0] == 15 and n[2] in (7, 8):
                pass
            elif w >> 20 & 1:
                u.reg_write(r(w >> 12 & 15), cp.get(n, 0))
            else:
                cp[n] = u.reg_read(r(w >> 12 & 15))
                log.append(('CP',) + n + (cp[n],))
        elif w & 0x0FE00000 == 0x0C400000:
            n = w >> 8 & 15, w >> 4 & 15, w & 15
            if w >> 20 & 1:
                for i, k in ((12, 0), (16, 1)):
                    u.reg_write(r(w >> i & 15), cp.get(n + (k,), 0))
            else:
                for i, k in ((12, 0), (16, 1)):
                    cp[n + (k,)] = u.reg_read(r(w >> i & 15))
                log.append(('CP2',) + n + (cp[n + (0,)], cp[n + (1,)]))
        elif w & 0xFFF00000 == 0xF1000000:
            pass
        elif w & 0x0FFFF0FF == 0x0320F002:
            look()
        elif w & 0x0FF0FFF0 == 0x0160F000:
            end.append(u.reg_read(r(w & 15)))
        elif w == 0xE1B0F00E:
            end.append(u.reg_read(UC_ARM_REG_LR))
            u.emu_stop()
        elif w & 0xFE50FFFF == 0xF8100A00:
            at = u.reg_read(UC_ARM_REG_SP) if w >> 16 & 15 == 13 else u.reg_read(r(w >> 16 & 15))
            end[:] = struct.unpack('<II', u.mem_read(at, 8))[::-1]
            u.emu_stop()
        else:
            done = False
        if done:
            u.reg_write(UC_ARM_REG_PC, a + 4)
    h = u.hook_add(UC_HOOK_CODE, code)
    s.err = None
    u.reg_write(UC_ARM_REG_CPSR, 0x1D3)
    try:
        u.emu_start(MONITOR, 0xFFFFFFFE, count=200_000)
    except UcError as e:
        end = ['%s at %08x' % (e, u.reg_read(UC_ARM_REG_PC))]
    end = end or ['stopped at %08x' % u.reg_read(UC_ARM_REG_PC)]
    u.hook_del(h)
    return cp, [x for x in s.log if x[0] == 'W'], end, s.peek(FLAGS), log


def last(writes):
    out = {}
    for _, size, a, v in writes:
        out[a] = v
    return out


def main():
    nor, vendor, build = sys.argv[1:4]
    nor = open(nor, 'rb').read().ljust(0x1000000, b'\xff')
    read = lambda n: open(os.path.join(vendor, n), 'rb').read()  # noqa: E731
    bc.setup(nor, build)
    quiet = systems.flash(nor[:0x100000], systems.environment([('a', 'b')]), {},
                          read('cust-%s.bin' % systems.QUIET[1]))
    bad = 0
    for name, ipl, base, bond, ours, cases in (
            ('plain', nor[:bc.IPL_ROOM], nor, 0x10, build, (0x4, 0xC)),
            ('dual-OS', read('ipl-%s.bin' % systems.QUIET[0]), quiet, 0, os.path.join(build, 'FAST_BOOT=3'),
             (0x4, 0xC))):
        mine = open(ours + '/ipl.bin', 'rb').read(), symbols(ours + '/ipl.elf')
        for flags in cases:
            v = second(installed(ipl, None, base, bond), flags)
            o = second(installed(*mine, systems.with_ipl(nor, mine[0]), bond), flags)
            why = []
            for k in sorted(set(v[0]) | set(o[0]), key=str):
                if v[0].get(k, 0) != o[0].get(k, 0) and k != MVBAR:
                    why.append('cp %s %x/%x' % (k, v[0].get(k, 0), o[0].get(k, 0)))
            a, b = last(v[1]), last(o[1])
            why += ['%08x %s/%s' % (k, a.get(k), b.get(k)) for k in sorted(set(a) | set(b)) if a.get(k) != b.get(k)]
            if v[2] != [0x1D3, ENTRY] or not v[1]:
                why.append('the vendor ended %s after %u writes' % (v[2], len(v[1])))
            if v[2] != o[2] or v[3] != o[3]:
                why.append('starts %s flags %x / %s flags %x' % (v[2], v[3], o[2], o[3]))
            bad += bool(why)
            print('%s, flags %x: %s, world %s, %u coprocessor and %u bus writes' % (
                name, flags, ', '.join(why) or 'ok', ('secure', 'normal')[o[0].get(SCR, 0) & 1],
                len([x for x in v[4] if x[0] != 'ready']), len(v[1])))
            if '-v' in sys.argv:
                print(*['  %s %s' % (n, x) for n, r in (('vendor', v), ('ours', o)) for x in r[4] + r[1] + r[2]], sep='\n')
    print('%u differ' % bad)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

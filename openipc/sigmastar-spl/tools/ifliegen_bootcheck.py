#!/usr/bin/env python3
"""ifliegen_bootcheck.py VENDOR-NOR.bin BUILD-DIR [-k TEXT] [-v]: boot both chains to U-Boot.

VENDOR-NOR.bin is an OpenIPC boot image with the vendor's loaders, TF-A and flash tables.
BUILD-DIR has ipl.bin and, for all options, everything/ and nochain/ (all but CHAIN_CUST).
TF-A does not run: its image and arguments are looked at and the stage it is given is entered.
"""
import argparse
import lzma
import os
import random
import re
import struct
import sys
from concurrent.futures import ProcessPoolExecutor
from itertools import chain

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from unicorn import UC_HOOK_CODE  # noqa: E402
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,  # noqa: E402
                               UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)

import board  # noqa: E402
import ifado_bootcheck  # noqa: E402
from bootcheck import last, uimage  # noqa: E402
from compare import symbols  # noqa: E402
from emu import IMI, reg  # noqa: E402
from ifado_bootcheck import (ENTRY, Flash, FlashBoard, entries, fields, ident, named,  # noqa: E402
                             sealed)
from ifado_bootcheck import W25Q128  # noqa: E402
from ifliegen_builds import DELAY  # noqa: E402
from profiles import ifliegen as p  # noqa: E402

for m in (board, ifado_bootcheck):
    m.FSP, m.QSPI = reg(0x100D, 0), reg(0x100E, 0)
UBOOT, TFA = 0x23E00000, 0x27FE0000
IPL_ROOM, NRI, PNI, LIST, CUST = 0xC000, 0xC000, 0xD000, 0xE000, 0x16000
TFA_AT, UBOOT_AT, ENV_AT = 0x1D000, 0x24000, 0x40000
JOBS = 4
# the last transfer, progress codes, the console
SCRATCH = {0x100D, 0x1002, 0x1004, 0x1107}
# started for 10 s, the vendor's loaders leave it alone
WATCHDOG = {reg(0x0030, r) + i: v >> 8 * i & 0xFF for i in (0, 1)
            for r, v in ((0, 1), (4, 0x0E00), (5, 0x0727), (9, 0))}
CLOCK = {reg(0x1038, 0x32), reg(0x1015, 0x2A), reg(0x1016, 0x2A), reg(0x100E, 0x47),
         reg(0x100D, 0x03)}
# reads on both clock edges: openipl reads these chips with 0x0B at 54 MHz
DTR = (0xED, 0xEE)
SYNTH = 0x1039
TUNED = 0x1E
SRAM_GIFT = 0x1121
CS, OUT = reg(0x100E, 0x0A), reg(0x100D, 0x79)
G = {}


class LBoard(FlashBoard, p.Soc):
    tfa, waits = None, 0

    def rd(self, u, t, a, size, v, d):
        """With the DMA before it, the UART never says that it is empty."""
        if a == p.UART + 0x28 and self.peek(p.URDMA) & 2:
            self.poke(a, 0)
            self.waits += 1
            if self.waits > 1000:
                self.done('UART status in DMA mode')
            return
        super().rd(u, t, a, size, v, d)

    def wr(self, u, t, a, size, v, d):
        super().wr(u, t, a, size, v, d)
        if a == p.URDMA + 0x5C and self.uart.endswith(b'[HALT]'):
            self.done('halt')

    def by_hardware(self):
        return not self.peek(CS) & 1

    def transfer(self):
        """Without software chip select, one run of the FSP is one command."""
        if self.by_hardware():
            self.nor.select(True)
        super().transfer()
        if self.by_hardware() and not self.peek(OUT) & 0x1000:
            self.nor.select(False)

    def bdma(self):
        super().bdma()
        if self.by_hardware():
            self.nor.select(False)

    def boot(self, entry, limit=300_000_000):
        def at_tfa(u, *_):
            r = [u.reg_read(x) for x in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)]
            self.tfa = r, bytes(u.mem_read(TFA, len(G['tfa']))) == G['tfa']
            u.reg_write(UC_ARM_REG_LR, 0)
            u.reg_write(UC_ARM_REG_PC, r[0])
        self.u.hook_add(UC_HOOK_CODE, at_tfa, begin=TFA, end=TFA)
        return super().boot(entry, limit)


def wanted_sr(e, sr):
    """Status registers after a record. One with two bytes to write but one to read has 0 for the other."""
    sr = list(sr)
    for on, cmd, which, n, mask in fields(e):
        which = which or {0x31: 2, 0x11: 4}.get(cmd, 1)
        old = ([sr[i] for i in range(3) if which >> i & 1] + [0, 0])[:n]
        new = [v | mask >> 8 * k & 0xFF if on else v & ~(mask >> 8 * k) for k, v in enumerate(old)]
        if new != old:
            for i, v in zip({0x31: [1], 0x11: [2]}.get(cmd, [0, 1]), new):
                sr[i] = v & 0xFF
    return sr


def parts(nor, change):
    n = bytearray(nor.ljust(0x200000, b'\xff'))
    t = n[PNI:PNI + 0x800]
    size = struct.unpack_from('<I', t, 20)[0]
    recs = change([bytearray(t[24 + i:56 + i]) for i in range(0, size, 32)])
    body = b''.join(recs)
    body = struct.pack('<I', len(body)) + body
    n[PNI:PNI + 0x800] = (bytes(t[:16]) + struct.pack('<I', sum(body)) + body).ljust(0x800, b'\0')
    return n


def run(which, nor, kw):
    kw, nor = dict(kw), bytearray(nor)
    image, sym = G[which]
    if which != 'vendor':
        nor[:IPL_ROOM] = image.ljust(IPL_ROOM, b'\xff')
    flash = Flash(nor, kw.pop('ident', W25Q128), kw.pop('sr', (0, 0, 0)), kw.pop('ear', 0))
    b = LBoard(image, flash, bond=0x09, dram_mb=128, strap=kw.pop('strap', 0x20),
               delay=sym['delay_ticks'] if sym else {IMI + image.find(DELAY): 2}, **kw)
    return b.boot(IMI if sym else IMI + 0x20)


def clock(b):
    """What the flash clock registers hold after the setup, and the writes since the first command."""
    return [(hex(a), v) for a, v in sorted(last(b.log).items()) if a in CLOCK]


def untuned(data, ours, entry):
    """The vendor saves the read phase it has found for chips read on both edges."""
    if entry[0xF8] not in DTR:
        return data
    at = NRI + 0x100
    rec = bytearray(data[at:at + ENTRY])
    rec[TUNED] = ours[at + TUNED]
    return data[:at] + sealed(rec) + data[at + ENTRY:]


def check(job):
    name, which, nor, kw, want = job
    kw = dict(kw)
    nor = nor.ljust(kw.pop('size', 0x1000000), b'\xff')
    entry = kw.pop('entry', None)
    vkw = {k: v for k, v in kw.items() if k != 'rx'}
    v, o, bad = run('vendor', nor, vkw), run(which, nor, kw), []
    if o.err != want[1] or want[0] not in ('any', v.err):
        bad.append('ended %s / %s' % (v.err, o.err))
    if want[1] == 'U-Boot' and not bad:
        if bytes(o.u.mem_read(UBOOT, len(G['uboot']))) != G['uboot']:
            bad.append('U-Boot in DRAM')
        args = [UBOOT if which in ('default', 'nochain') else p_cust(), 0, 1, 0]
        if want[0] == 'U-Boot' and (o.tfa != (args, True) or v.tfa != ([p_cust(), 0, 1, 0], True)):
            bad.append('TF-A %s/%s' % (v.tfa, o.tfa))
    if want == ('U-Boot', 'U-Boot') and not bad:
        ddr_read = entry and entry[0xF8] in DTR
        a, b = last(v.log), last(o.log)
        # not for IPL_CUST, which does not stop it
        started = {x: b[x] for x in WATCHDOG if x in b}
        if started != (WATCHDOG if which in ('default', 'nochain') else {}):
            bad.append('watchdog %s' % started)
        for x in WATCHDOG:
            b.pop(x, None)
        bad += sorted({'%04x.%02x %s/%s' % (x >> 9 & 0x7FFF, (x & 0x1FF) >> 2, a.get(x), b.get(x))
                       for x in set(a) | set(b)
                       if a.get(x) != b.get(x) and x >> 9 & 0x7FFF not in SCRATCH
                       and not (ddr_read and (x & ~3 in CLOCK or x >> 9 & 0x7FFF == SYNTH))})
        if any(x[2] >> 9 & 0x7FFF == SRAM_GIFT for y in (v, o) for x in y.log):
            bad.append('bank 1121 touched')
        if v.nor.ear != o.nor.ear:
            bad.append('upper half %s/%s' % (v.nor.ear, o.nor.ear))
        if entry and o.nor.sr != wanted_sr(entry, kw.get('sr', (0, 0, 0))):
            bad.append('status %s, not as the record says' % o.nor.sr)
        if v.nor.sr != o.nor.sr and not (entry and any(not f[2] for f in fields(entry))):
            bad.append('status %s/%s' % (v.nor.sr, o.nor.sr))
        if clock(v) != clock(o) and not ddr_read:
            bad.append('flash clock %s/%s' % (clock(v), clock(o)))
    wrote = [x.nor.data[IPL_ROOM:] != nor[IPL_ROOM:] for x in (v, o)]
    if which == 'default' and wrote[1]:
        bad.append('the default build wrote flash')
    if which != 'default' and name.startswith('list') and \
            untuned(v.nor.data, o.nor.data, entry)[IPL_ROOM:] != o.nor.data[IPL_ROOM:]:
        bad.append('flash contents')
    return name, which, bad, (v.uart + b'\n-- ours --\n' + o.uart).decode('latin1'), wrote[0]


def p_cust():
    return G['cust']


def jobs(nor, chips):
    ok, r, out = ('U-Boot', 'U-Boot'), random.Random(7), []

    def add(name, image=nor, want=ok, builds=('default',), **kw):
        out.extend((name, w, bytes(image), dict(kw), want) for w in builds)

    def table(e):
        n = bytearray(nor)
        n[NRI + 0x100:NRI + 0x100 + ENTRY] = sealed(e)
        return n

    add('stock', builds=('default', 'everything', 'nochain'))
    stock = bytes(nor[NRI + 0x100:NRI + 0x100 + ENTRY])
    listed = {ident(e) for e in entries(nor[LIST:CUST])}
    for i, e in enumerate(chips):
        size = struct.unpack_from('<I', e, 0x24)[0]
        kw = dict(ident=ident(e), size=max(size, 0x1000000))
        add('chip %s' % ident(e).hex(), table(e), builds=(('default', 'nochain')[i % 2],), entry=e,
            sr=[r.getrandbits(8) & 0xFE for _ in range(3)], **kw)
        if ident(e) in listed and ident(e) != ident(stock):
            add('list %s' % ident(e).hex(), builds=('default', 'nochain'), entry=e, **kw)
    for mhz in (54, 85, 86, 103, 104, 107, 108, 132, 133):
        e = bytearray(stock)
        e[0x18] = mhz
        add('clock %d' % mhz, table(e))
    e = bytearray(stock)
    e[0x2C] |= 1
    add('no dma', table(e))
    for cmd, dummy in ((0x0B, 8), (0x3B, 8), (0xBB, 4), (0xEB, 6)):
        e = bytearray(stock)
        e[0xF8], e[0x101] = cmd, dummy
        add('read %02x' % cmd, table(e))
    add('unknown chip', ident=b'\x12\x34\x56', want=('any', 'U-Boot'), builds=('default', 'nochain'))
    add('upper half left on', ear=1, size=0x2000000, want=('any', 'U-Boot'))
    add('strap 2', strap=0x02)
    for s in (0x04, 0x10, 0x88, 0x408, 0x1000, 0x4000):
        add('strap %x' % s, strap=s, want=('any', 'halt'))
    n = struct.unpack_from('>I', nor, UBOOT_AT + 12)[0]
    ub = bytes(nor[UBOOT_AT:UBOOT_AT + 0x40 + n])

    def two(good):
        def change(recs):
            u = named(recs, b'UBOOT')
            u[17] = 1
            struct.pack_into('<I', u, 24, 0x80000)
            spare = bytearray(u)
            spare[16], spare[17], spare[18] = 1, 0, 0
            struct.pack_into('<I', spare, 20, 0x60000)
            struct.pack_into('<I', u, 20, UBOOT_AT if good else 0x100000)
            return recs + [spare]
        x = parts(nor, change)
        x[0x60000:0x60000 + len(ub)] = ub
        return x

    def moved(recs):
        struct.pack_into('<I', named(recs, b'UBOOT'), 20, 0x70000)
        return recs
    add('backup unused', two(True))
    add('backup used', two(False))
    x = parts(nor, moved)
    x[0x70000:0x70000 + len(ub)] = ub
    x[UBOOT_AT:ENV_AT] = b'\xff' * (ENV_AT - UBOOT_AT)
    add('partition moved', x)
    x = bytearray(nor)
    x[PNI:PNI + 0x1000] = b'\xff' * 0x1000
    add('no partition table', x, want=('any', 'U-Boot'))
    for name, at in (('damaged U-Boot', UBOOT_AT + 0x100),):
        x = bytearray(nor)
        x[at] ^= 1
        add(name, x, want=('any', 'halt'))
    for name, at in (('damaged TF-A header', TFA_AT + 13), ('damaged TF-A', TFA_AT + 0x100)):
        x = bytearray(nor)
        x[at] ^= 1
        add(name, x, want=('any', 'U-Boot'))
    img = uimage(lzma.decompress(ub[64:]), 0, UBOOT, UBOOT)
    x = parts(nor, lambda recs: [struct.pack_into('<II', named(recs, b'UBOOT'), 20, 0x100000,
                                                  0x80000), recs][1])
    x[0x100000:0x100000 + len(img)] = img
    add('raw stored', x, want=('any', 'U-Boot'))
    add('serial', want=('any', 'U-Boot'), rx=ub, regs={reg(0x1004, 0x03): 0x1C06})
    return out


def setup(nor, build):
    n = struct.unpack_from('>I', nor, UBOOT_AT + 12)[0]
    G['uboot'] = lzma.decompress(nor[UBOOT_AT + 0x40:UBOOT_AT + 0x40 + n])
    n = struct.unpack_from('>I', nor, TFA_AT + 12)[0]
    G['tfa'] = bytes(nor[TFA_AT + 0x40:TFA_AT + 0x40 + n])
    G['cust'] = 0x22400000
    G['vendor'] = bytes(nor[:IPL_ROOM]).rstrip(b'\xff'), None
    for name, d in (('default', ''), ('everything', 'everything'), ('nochain', 'nochain')):
        at = os.path.join(build, d, 'ipl')
        if os.path.exists(at + '.bin'):
            G[name] = open(at + '.bin', 'rb').read(), symbols(at + '.elf')


def main():
    a = argparse.ArgumentParser()
    a.add_argument('nor')
    a.add_argument('build')
    a.add_argument('--chips', action='append', default=[], help='more images with chip records')
    a.add_argument('-v', action='store_true')
    a.add_argument('-k', default='')
    a = a.parse_args()
    nor = open(a.nor, 'rb').read()[:0x50000]
    chips = {}
    for f in [nor] + [open(x, 'rb').read() for x in a.chips]:
        for e in entries(f[:0x60000]):
            chips.setdefault(ident(e), e)
    setup(nor, a.build)
    todo = [j for j in jobs(nor, list(chips.values())) if re.search(a.k, j[0]) and j[1] in G]
    bad = 0
    # the generic timer runs on wall clock: serial timeouts need an idle worker
    alone = [j for j in todo if j[0] == 'serial']
    todo = [j for j in todo if j[0] != 'serial']
    with ProcessPoolExecutor(JOBS, initializer=setup, initargs=(nor, a.build)) as ex:
        for name, which, why, uart, wrote in chain(ex.map(check, todo), map(check, alone)):
            bad += bool(why)
            if why or a.v:
                print('%s (%s): %s%s' % (name, which, ', '.join(why) or 'ok',
                                         ' [vendor wrote flash]' if wrote else ''), flush=True)
            if a.v:
                print(uart)
    print('%u boots, %u chips, %u differ' % (len(todo) + len(alone), len(chips), bad))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

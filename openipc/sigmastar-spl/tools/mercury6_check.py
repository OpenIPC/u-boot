#!/usr/bin/env python3
"""Checks of openipl's mercury6 image beyond the DRAM: eFuse service, partition table, NOR reads.

mercury6_check.py VENDOR-IPL.bin NOR.bin [--out DIR]

NOR.bin is an OpenIPC boot image for SSC359G.
"""
import argparse
import lzma
import os
import random
import struct
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UcError  # noqa: E402
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_R1,  # noqa: E402
                               UC_ARM_REG_R2, UC_ARM_REG_SP)
from compare import events, name, symbols  # noqa: E402
from emu import DRAM, IMI, UART  # noqa: E402
from profiles import mercury6 as p  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SERVICE, RESULT = IMI + 0x10, IMI + 0x10000
OTP_DATA = p.reg(0x1018, 0x32)
WINDOW, BDMA = 0x14000000, p.reg(0x1002, 0)
STRAP, CHIP = p.reg(0x0038, 0x70), p.reg(0x001E, 0)
UBOOT = 0x23E00000
TABLES = (0xA000, 0xC000, 0xF000, 0x20000, 0x40000, 0x80000)


class Otp(p.Soc):
    """A read gives a value that depends on the word asked for."""

    def on_write(self, a, size, v):
        super().on_write(a, size, v)
        if a == p.reg(0x1018, 0x02):
            r = random.Random(v)
            self.poke(OTP_DATA, r.getrandbits(16))
            self.poke(OTP_DATA + 4, r.getrandbits(16))

    def serve(self, op, where, v):
        self.u.mem_write(RESULT, b'\xa5' * 0x120)
        for r, x in ((UC_ARM_REG_R0, op), (UC_ARM_REG_R1, where), (UC_ARM_REG_R2, v),
                     (UC_ARM_REG_LR, IMI + 0x3F000)):
            self.u.reg_write(r, x)
        self.u.emu_stop()
        return self.run_from(SERVICE)

    def run_from(self, at):
        self.stop_at = IMI + 0x3F000

        def code(_u, a, _size, _d):
            self.step(a)
            if a == self.stop_at:
                self.done('stop')
        self.u.hook_add(UC_HOOK_CODE, code, begin=IMI, end=IMI + 0x3FFFF)
        self.u.reg_write(UC_ARM_REG_SP, p.STACK)
        self.u.mem_write(self.stop_at, bytes.fromhex('00f020e3') * 4)
        self.u.emu_start(at, 0xFFFFFFFE, count=5_000_000)
        return bytes(self.u.mem_read(RESULT, 0x110))


class Board(p.Soc):
    """The NOR behind its window and BDMA."""

    def __init__(self, image, nor, chip=0xF4, rev=0, strap=0x20, rx=b'', **kw):
        self.rx, self.sized = bytearray(rx), False
        self.nor, self.dma, self.direct = nor, 0, 0
        self.chip, self.strap = chip, strap
        super().__init__(image, rev=rev, whole=True, dram_mb=128, **kw)

    def setup(self):
        super().setup()
        self.poke(CHIP, self.chip)
        self.poke(STRAP, self.strap)
        self.poke(p.reg(0x1022, 0x10), 0x1000)
        self.u.mem_map(WINDOW, 0x1000000)
        self.u.mem_write(WINDOW, bytes(self.nor))
        self.u.hook_add(UC_HOOK_MEM_READ, self.window, begin=WINDOW, end=WINDOW + 0xFFFFFF)

    def rd(self, u, t, a, size, v, d):
        if self.sized and a == UART + 0x28:
            self.poke(a, 0x60 | bool(self.rx))
        elif self.sized and a == UART and self.rx:
            self.poke(a, self.rx.pop(0))
        super().rd(u, t, a, size, v, d)

    def boot(self, sym):
        """Like run(), but the decompressor goes without a hook on every instruction."""
        def code(_u, a, _size, _d):
            self.step(a)

        def ends(why):
            return lambda *_: self.done(why)

        def halts(u, *_):
            text = bytes(u.mem_read(u.reg_read(UC_ARM_REG_R0), 80))
            self.done('halt: ' + text.split(b'\0')[0].decode('latin1'))
        first = min(a for n, a in sym.items() if n.startswith('xz_'))
        after = min(a for a in sym.values() if a > sym['xz_dec_init'])
        self.u.hook_add(UC_HOOK_CODE, code, begin=IMI, end=first - 1)
        self.u.hook_add(UC_HOOK_CODE, code, begin=after, end=IMI + 0x3FFFF)
        self.u.hook_add(UC_HOOK_CODE, ends('sized'), begin=sym['ddr_done'], end=sym['ddr_done'])
        self.u.hook_add(UC_HOOK_CODE, ends('U-Boot'), begin=UBOOT, end=UBOOT + 3)
        self.u.hook_add(UC_HOOK_CODE, halts, begin=sym['halt'], end=sym['halt'] + 1)
        self.u.reg_write(UC_ARM_REG_SP, p.STACK)
        try:
            self.u.emu_start(sym['entry'], 0xFFFFFFFE, count=self.limit)
            if self.err == 'sized':
                self.err, self.sized = None, True
                self.u.hook_del(self.h_dram)
                self.u.hook_del(self.h_high)
                self.u.emu_start(self.u.reg_read(UC_ARM_REG_LR), 0xFFFFFFFE, count=self.limit)
        except UcError as e:
            self.err = str(e)
        return self

    def window(self, *_):
        self.direct += 1

    def on_write(self, a, size, v):
        if a == p.LAST:
            return
        super().on_write(a, size, v)
        if a == BDMA and v & 1:
            src, dst, n = (self.peek(BDMA + 4 * i) | self.peek(BDMA + 4 * i + 4) << 16
                           for i in (4, 6, 8))
            assert self.peek(BDMA + 8) == 0x4035 and not (src | dst | n) & 15
            self.u.mem_write(DRAM + dst, bytes(self.nor[src:src + n]))
            self.dma += n
            self.after(BDMA + 4, 8)


def build(out, config):
    subprocess.run(['make', '-s', '-C', ROOT, 'SOC=mercury6', 'OUT=' + os.path.abspath(out),
                    'CONFIG=' + config], check=True, stdout=subprocess.DEVNULL)
    return open(out + '/ipl.bin', 'rb').read(), symbols(out + '/ipl.elf')


def refused(op, where):
    """What ours answers with an error: a word past a 4-byte field, and op 3, which does nothing.

    The vendor writes the word and reports success for both.
    """
    past = op == 1 and where & 0xFFFFFF == 4 and where >> 24 in (1, 2, 3, 4, *range(9, 0x11))
    return b'\x02\xff' if past else b'\x03\xff' if op == 3 else None


def otp(vendor, ours, sym):
    cases = [(2, i << 24, 0) for i in range(0x20)]
    cases += [(1, i << 24 | at, 0x12345678 + i) for i in range(0x1C) for at in (0, 4, 0xC, 0xFC)]
    cases += [(op, 1 << 24, 5) for op in (0, 3, 4)]
    bad = kept = 0
    for c in cases:
        v = Otp(vendor, delay=p.VENDOR_DELAYS, skip_delays=True)
        o = Otp(ours, delay=sym['delay_ticks'], skip_delays=True)
        rv, ro = v.serve(*c), o.serve(*c)
        if refused(*c[:2]):
            kept += 1
            same = ro[:2] == refused(*c[:2]) and not events(o)
        else:
            same = rv == ro and events(v) == events(o)
        if not same:
            bad += 1
            if bad < 6:
                at = next((i for i, (a, b) in enumerate(zip(events(v), events(o))) if a != b), -1)
                print('eFuse service', [hex(x) for x in c], rv[:8].hex(), ro[:8].hex(),
                      len(events(v)), len(events(o)), at,
                      [[name(x) for x in e[max(0, at - 1):at + 2]] for e in (events(v), events(o))])
    print('eFuse service: %u requests, %u differ, %u refused by ours only' % (len(cases), bad, kept))
    return bad


def layouts(nor, uboot):
    """Every place of the table, no table, broken images; what U-Boot should be."""
    ui, table = nor[0x20000:0x40000], nor[0xF000:0x10000]

    def put(*parts):
        d = bytearray(b'\xff' * (1 << 24))
        for at, x in parts:
            d[at:at + len(x)] = x
        return d

    yield 'OpenIPC layout', put((0xF000, table), (0x20000, ui)), uboot
    yield 'no table', put((0x20000, ui)), uboot
    record = table.index(b'UBOOT\0') - 0x20
    for t in TABLES:
        moved = bytearray(table)
        struct.pack_into('<Q', moved, record + 8, 0x100000)
        yield 'table at %#x, U-Boot moved' % t, put((t, moved), (0x100000, ui)), uboot
    broken = bytearray(ui)
    broken[0x200] ^= 1
    yield 'broken U-Boot', put((0xF000, table), (0x20000, broken)), None
    yield 'empty flash', put(), None


def one_boot(job):
    title, nor, uboot, image, sym, chip, rev, strap = job
    serial = strap not in (2, 0x20)
    b = Board(image, b'\xff' * 16 if serial else nor, chip, rev, strap,
              nor if serial else b'', delay=sym['delay_ticks'], skip_delays=True,
              limit=400_000_000)
    b.boot(sym)
    if uboot is None:
        good = str(b.err).startswith('halt')
    else:
        good = b.err == 'U-Boot' and b.u.mem_read(UBOOT, len(uboot)) == uboot and \
            (b.dma > 0x10000) == (not serial and (chip != 0xF4 or rev == 1))
    return good, '%s, chip %x rev %d: ended %s, %d bytes by BDMA, %d direct reads; %r' % \
        (title, chip, rev, b.err, b.dma, b.direct, b.uart.decode()[-120:])


def boots(nor, image, sym, uboot, verbose):
    jobs = [(*x, image, sym, chip, rev, 0x20) for x in layouts(nor, uboot)
            for chip, rev in ((0xF4, 0), (0xF4, 1), (0xF9, 0))]
    ui = nor[0x20000:0x20040 + int.from_bytes(nor[0x2000C:0x20010], 'big')]
    jobs += [('serial, strap %#x' % s, ui, uboot, image, sym, 0xF4, 0, s) for s in (0, 0x1000)]
    bad = 0
    with ProcessPoolExecutor(4) as ex:
        for good, text in ex.map(one_boot, jobs):
            bad += not good
            if verbose or not good:
                print('%s: %s' % ('ok' if good else 'WRONG', text))
    print('NOR and serial boots: %u, %u wrong' % (len(jobs), bad))
    return bad


def main():
    a = argparse.ArgumentParser()
    a.add_argument('vendor')
    a.add_argument('nor')
    a.add_argument('--out', default=ROOT + '/build/mercury6-check')
    a.add_argument('-v', action='store_true')
    a = a.parse_args()
    vendor, nor = open(a.vendor, 'rb').read(), open(a.nor, 'rb').read()
    n = int.from_bytes(nor[0x2000C:0x20010], 'big')
    bad = otp(vendor, *build(a.out + '/otp', 'EFUSE_SERVICE=1'))
    bad += boots(nor, *build(a.out + '/boot', ''),
                 lzma.decompress(nor[0x20040:0x20040 + n]), a.v)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

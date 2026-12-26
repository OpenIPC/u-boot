#!/usr/bin/env python3
"""ifado_bootcheck.py VENDOR-NOR.bin BUILD-DIR [-k TEXT] [-v]: boot both chains to U-Boot.

VENDOR-NOR.bin is a stock OpenIPC boot image with the vendor's loaders and flash tables.
BUILD-DIR has ipl.bin and, for all options, everything/ and nochain/ (all but CHAIN_CUST).
"""
import argparse
import hashlib
import lzma
import os
import random
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor
from itertools import chain

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from unicorn import UC_HOOK_CODE, UC_HOOK_INSN_INVALID, UcError  # noqa: E402
from unicorn.arm_const import UC_ARM_REG_CPSR, UC_ARM_REG_PC, UC_ARM_REG_SP  # noqa: E402

from board import BDMA, FSP, QSPI, Board, Nor  # noqa: E402
from bootcheck import last, uimage, writes  # noqa: E402
from compare import symbols  # noqa: E402
from emu import IMI, UART, reg  # noqa: E402
from profiles import ifado as p  # noqa: E402

UBOOT = 0x23E00000
ENTRY = 0x300
STRAP = reg(0x0038, 0x70)
W25Q128 = b'\xef\x40\x18'
BIST_END = {reg(0x1012, 0x72), reg(0x1012, 0x73)}
# where each vendor IPL has its delay, what it sets up that openipl leaves out by default, its BIST range
VENDORS = {'b3aba10d': (0xA0001188, set(), set()),
           '1d3e027b': (0xA0000A48, {0x0030, 0x1034}, BIST_END),
           'd37e861a': (0xA0000F46, {0x1034}, BIST_END)}
VENDOR_DELAY = {}
JOBS = 8
# the last transfer, progress codes, zeros the vendor writes to unused pattern registers
SCRATCH = {0x0016, 0x1002, 0x1004}
CLOCK = reg(0x000E, 0x20)
G = {}


class FlashBoard(p.Soc):
    CPSR = 0x1D3
    transfer, bdma, coproc = Board.transfer, Board.bdma, Board.coproc

    def __init__(self, image, nor, rx=b'', strap=0x10, **kw):
        self.nor, self.rx, self.strap = nor, bytearray(rx), strap
        super().__init__(image, **kw)
        self.poke(STRAP, strap)
        self.poke(reg(0x1121, 0x38), 3)
        self.poke(reg(0x1022, 0x10), 0x1000)

    def rd(self, u, t, a, size, v, d):
        if a == UART + 0x28:
            self.poke(a, 0x60 | bool(self.rx))
            return
        if a == UART and self.rx:
            self.poke(a, self.rx.pop(0))
            return
        super().rd(u, t, a, size, v, d)

    def wr(self, u, t, a, size, v, d):
        super().wr(u, t, a, size, v, d)
        v &= (1 << 8 * size) - 1
        if a == UART and self.uart.endswith((b'[HALT]', b'send tabs')):
            self.done('halt')
        elif a == QSPI + 0x28:
            self.nor.select(not v & 2)
        elif a == FSP + 0x1B4 and v & 1:
            self.transfer()
        elif a == FSP + 0x1BC:
            self.poke(FSP + 0x1B8, 0)
        elif a == BDMA and v & 1:
            self.bdma()

    def boot(self, entry, limit=300_000_000):
        """Every instruction is watched up to the first flash command, then only the bus."""
        def code(u, a, _size, _d):
            if self.nor.used:
                u.emu_stop()
                return
            self.step(a)

        def at_uboot(*_):
            self.done('U-Boot')
        u = self.u
        u.hook_add(UC_HOOK_CODE, at_uboot, begin=UBOOT, end=UBOOT)
        u.hook_add(UC_HOOK_INSN_INVALID, self.coproc)
        watch = u.hook_add(UC_HOOK_CODE, code, begin=IMI, end=IMI + 0x3FFFF)
        u.reg_write(UC_ARM_REG_CPSR, self.CPSR)
        u.reg_write(UC_ARM_REG_SP, p.STACK)
        try:
            u.emu_start(entry, 0xFFFFFFFE, count=limit)
            if not self.err and self.nor.used:
                u.hook_del(watch)
                u.hook_del(self.h_dram)
                thumb = u.reg_read(UC_ARM_REG_CPSR) >> 5 & 1
                u.emu_start(u.reg_read(UC_ARM_REG_PC) | thumb, 0xFFFFFFFE, count=limit)
        except UcError as e:
            self.err = str(e)
        self.err = self.err or 'count, pc %08x' % u.reg_read(UC_ARM_REG_PC)
        return self


class Flash(Nor):
    used = False

    def select(self, low):
        self.used |= low
        super().select(low)


def nri_at(nor):
    """The flash tables follow the vendor's IPL, the partitions 0x1000 further, the list 0x2000."""
    return struct.unpack_from('<H', nor, 8)[0] + 0xFFF & ~0xFFF


def pni_at(nor):
    return next(at for at in range(0x1000, len(nor), 0x800)
                if nor[at:at + 16] == b'SSTARSEMICIS0001')


def cust_at(nor):
    return struct.unpack_from('<I', named(records(nor), b'IPL_CUST'), 20)[0]


def records(nor):
    at = pni_at(nor)
    size = struct.unpack_from('<I', nor, at + 20)[0]
    return [bytearray(nor[at + 24 + i:at + 56 + i]) for i in range(0, size, 32)]


def sealed(entry):
    e = bytearray(entry)
    struct.pack_into('<I', e, 4, zlib.crc32(e[8:]))
    return bytes(e)


def entries(data):
    """All the flash chip records of an image, one per chip."""
    found, at = {}, data.find(b'NRIF')
    while at >= 0:
        e = data[at:at + ENTRY]
        if len(e) == ENTRY and sealed(e) == e:
            found.setdefault(ident(e), e)
        at = data.find(b'NRIF', at + 4)
    return list(found.values())


def ident(e):
    return bytes(e[9:9 + e[8]])


def fields(e):
    """The status fields a record has cleared, then set: (value, register, mask, is asked for)."""
    for at in (0xA4, 0x84) + ((0xE8,) if e[0xD4] else ()):
        cmd, which, n, mask = struct.unpack_from('<B3xI2xHH', e, at)
        if n:
            yield at == 0xE8, cmd, which, n, mask


def wanted_sr(e, sr):
    """Status registers after e: those a record forgets to name are taken from the command."""
    sr = list(sr)
    for on, cmd, which, n, mask in fields(e):
        which = which or {0x31: 2, 0x11: 4}.get(cmd, 1)
        read = [i for i in range(3) if which >> i & 1][:n]
        to = {0x31: [1], 0x11: [2]}.get(cmd, [0, 1])[:n]
        old = [sr[i] for i in read]
        if on == all(v & (mask >> 8 * k & 0xFF) for k, v in enumerate(old) if mask >> 8 * k & 0xFF):
            continue
        for k, i in enumerate(to):
            m = mask >> 8 * k & 0xFF
            sr[i] = old[k] | m if on else old[k] & ~m
    return sr


def parts(nor, change):
    n, at = bytearray(nor), pni_at(nor)
    body = b''.join(change(records(nor)))
    body = struct.pack('<I', len(body)) + body
    n[at:at + 0x800] = (bytes(n[at:at + 16]) + struct.pack('<I', sum(body)) + body).ljust(0x800, b'\0')
    return n


def named(recs, name):
    return next(r for r in recs if bytes(r[:16]).rstrip(b'\0') == name)


def run(which, nor, kw):
    kw, nor = dict(kw), bytearray(nor)
    image, sym = G[which]
    if which != 'vendor':
        nor[:G['nri']] = image.ljust(G['nri'], b'\xff')
    flash = Flash(nor, kw.pop('ident', W25Q128), kw.pop('sr', (0, 0, 0)), kw.pop('ear', 0))
    bond = G['bond']
    b = FlashBoard(image, flash, bond=bond, dram_mb=128 if bond & 3 else 64,
                   delay=sym['delay_ticks'] if sym else VENDOR_DELAY, **kw)
    return b.boot(IMI if sym else IMI + 0x20)


def check(job):
    name, which, nor, kw, want = job
    nor = nor.ljust(kw.pop('size', 0x1000000), b'\xff')
    entry = kw.pop('entry', None)
    vkw = {k: v for k, v in kw.items() if k != 'rx'}
    v, o, bad = run('vendor', nor, vkw), run(which, nor, kw), []
    if o.err != want[1] or want[0] not in ('any', v.err):
        bad.append('ended %s / %s' % (v.err, o.err))
    if want[1] == 'U-Boot' and not bad and name.startswith('raw') is False:
        if bytes(o.u.mem_read(UBOOT, len(G['uboot']))) != G['uboot']:
            bad.append('U-Boot in DRAM')
    if want == ('U-Boot', 'U-Boot') and not bad:
        a, b = last(v.log), last(o.log)
        bad += sorted({'%04x.%02x %s/%s' % (x >> 9 & 0x7FFF, (x & 0x1FF) >> 2, a.get(x), b.get(x))
                       for x in set(a) | set(b)
                       if a.get(x) != b.get(x) and x >> 9 & 0x7FFF not in SCRATCH | G['extra'] and
                       x & ~3 not in G['bist']})
        if v.nor.ear != o.nor.ear:
            bad.append('upper half %s/%s' % (v.nor.ear, o.nor.ear))
        if entry and o.nor.sr != wanted_sr(entry, kw.get('sr', (0, 0, 0))):
            bad.append('status %s, not as the record says' % o.nor.sr)
        if v.nor.sr != o.nor.sr and not (entry and any(not f[2] for f in fields(entry))):
            bad.append('status %s/%s' % (v.nor.sr, o.nor.sr))
        clocks = [writes(x, lambda a: a == CLOCK) for x in (v, o)]
        if clocks[0][-2:] != clocks[1][-2:]:
            bad.append('flash clock %s/%s' % tuple(clocks))
    wrote = [x.nor.data[G['nri']:] != nor[G['nri']:] for x in (v, o)]
    if which == 'default' and wrote[1]:
        bad.append('the default build wrote flash')
    if which != 'default' and name.startswith('list') and \
            v.nor.data[G['nri']:] != o.nor.data[G['nri']:]:
        bad.append('flash contents')
    return name, which, bad, (v.uart + b'\n-- ours --\n' + o.uart).decode('latin1'), wrote[0]


def jobs(nor, chips):
    ok, r, out = ('U-Boot', 'U-Boot'), random.Random(7), []
    nri = G['nri']

    def add(name, image=nor, want=ok, builds=('default',), **kw):
        out.extend((name, w, bytes(image), dict(kw), want) for w in builds)

    def table(e):
        n = bytearray(nor)
        n[nri + 0x100:nri + 0x100 + ENTRY] = sealed(e)
        return n

    add('stock', builds=('default', 'everything', 'nochain'))
    stock = bytes(nor[nri + 0x100:nri + 0x100 + ENTRY])
    listed = {ident(e) for e in entries(nor[nri + 0x2000:cust_at(nor)])}
    for i, e in enumerate(chips):
        size = struct.unpack_from('<I', e, 0x24)[0]
        kw = dict(entry=e, ident=ident(e), sr=[r.getrandbits(8) & 0xFE for _ in range(3)],
                  size=max(size, 0x1000000))
        add('chip %s' % ident(e).hex(), table(e), builds=(('default', 'nochain')[i % 2],), **kw)
        if ident(e) in listed and ident(e) != ident(stock):
            add('list %s' % ident(e).hex(), builds=('default', 'nochain'), ident=ident(e),
                size=max(size, 0x1000000))
    for mhz in (54, 85, 86, 107, 108, 133):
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
    for s in (0x20, 0x10):
        add('strap %x' % s, strap=s)
    for s in (0x04, 0x08, 0x1000):
        add('strap %x' % s, strap=s, want=('any', 'halt'))

    n = struct.unpack_from('>I', nor, 0x2000C)[0]
    ub = bytes(nor[0x20000:0x20040 + n])

    def two(good):
        def change(recs):
            u = named(recs, b'UBOOT')
            recs = [x for x in recs if x is u or bytes(x[:6]) != b'UBOOT\0']
            u[17] = 1
            struct.pack_into('<I', u, 24, 0x80000)
            spare = bytearray(u)
            spare[16], spare[17], spare[18] = 1, 0, 0
            struct.pack_into('<I', spare, 20, 0x60000)
            struct.pack_into('<I', u, 20, 0x20000 if good else 0x100000)
            return recs + [spare]
        x = parts(nor, change)
        x[0x60000:0x60000 + len(ub)] = ub
        return x

    def moved(recs):
        for x in recs:
            if bytes(x[:6]) == b'UBOOT\0':
                struct.pack_into('<I', x, 20, 0x70000)
        return recs
    add('backup unused', two(True))
    add('backup used', two(False))
    x = parts(nor, moved)
    x[0x70000:0x70000 + len(ub)] = ub
    x[0x20000:0x30000] = b'\xff' * 0x10000
    add('partition moved', x)
    x = bytearray(nor)
    x[nri + 0x1000:nri + 0x2000] = b'\xff' * 0x1000
    add('no partition table', x, want=('halt', 'U-Boot'))
    x = bytearray(nor)
    x[0x20100] ^= 1
    x[0xC0100] ^= 1
    add('damaged U-Boot', x, want=('any', 'halt'))
    plain = lzma.decompress(ub[64:])
    img = uimage(plain, 0, UBOOT, UBOOT)
    x = parts(nor, lambda recs: [struct.pack_into('<II', named(recs, b'UBOOT'), 20, 0x100000,
                                                  0x80000), recs][1])
    x[0x100000:0x100000 + len(img)] = img
    add('raw stored', x, want=('any', 'U-Boot'))
    mark = {reg(0x1004, 0x03): 0x1C06}
    add('serial', want=('any', 'U-Boot'), rx=ub, regs=mark)
    return out


def setup(nor, build, bond=0x15):
    G['bond'] = bond
    G['nri'] = nri_at(nor)
    n = struct.unpack_from('>I', nor, 0x2000C)[0]
    G['uboot'] = lzma.decompress(nor[0x20040:0x20040 + n])
    ipl = bytes(nor[:struct.unpack_from('<H', nor, 8)[0]])
    delay, G['extra'], G['bist'] = VENDORS[hashlib.md5(ipl).hexdigest()[:8]]
    VENDOR_DELAY[delay] = 2
    G['vendor'] = ipl, None
    for name, d in (('default', ''), ('everything', 'everything'), ('nochain', 'nochain')):
        at = os.path.join(build, d, 'ipl')
        if os.path.exists(at + '.bin'):
            G[name] = open(at + '.bin', 'rb').read(), symbols(at + '.elf')


def main():
    a = argparse.ArgumentParser()
    a.add_argument('nor')
    a.add_argument('build')
    a.add_argument('--bond', type=lambda x: int(x, 0), default=0x15, help='package strap')
    a.add_argument('--chips', action='append', default=[], help='more images with chip records')
    a.add_argument('-v', action='store_true')
    a.add_argument('-k', default='')
    a = a.parse_args()
    nor = open(a.nor, 'rb').read()
    chips = {}
    for f in [nor] + [open(x, 'rb').read() for x in a.chips]:
        for e in entries(f[:0x60000]):
            chips.setdefault(ident(e), e)
    setup(nor, a.build, a.bond)
    todo = [j for j in jobs(nor, list(chips.values())) if a.k in j[0] and j[1] in G]
    bad = 0
    # the generic timer runs on wall clock: serial timeouts need an idle worker
    alone = [j for j in todo if j[0] == 'serial']
    todo = [j for j in todo if j[0] != 'serial']
    with ProcessPoolExecutor(JOBS, initializer=setup, initargs=(nor, a.build, a.bond)) as ex:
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

#!/usr/bin/env python3
"""iford_bootcheck.py VENDOR-NOR.bin BUILD-DIR [-k TEXT] [-v]: boot both chains to U-Boot.

VENDOR-NOR.bin is a stock OpenIPC boot image with the vendor's loaders and flash tables.
BUILD-DIR has ipl.bin and, for options, sub-directories: everything/ and nochain/.
"""
import argparse
import lzma
import os
import random
import struct
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ifado_bootcheck as f  # noqa: E402
from bootcheck import last, uimage, writes  # noqa: E402
from compare import symbols  # noqa: E402
from emu import IMI, reg  # noqa: E402
from iford_builds import DELAY_HEAD, steps  # noqa: E402
from profiles import iford as p  # noqa: E402

UBOOT = 0x23E00000
IPL_ROOM, NRI, PNI, LIST, LIST_END = 0xE000, 0xE000, 0xF000, 0x10000, 0x18000
UBOOT_AT, UBOOT_ROOM = 0x1F000, 0x31000
STRAP = 0x20
TUNED = (4, 5, 6, 7, 0x1E, 0x2C, 0xF8, 0x101)     # checksum, read phase, flags, command, dummies
f.PNI = PNI
# the last transfer, progress codes
SCRATCH = {0x100D, 0x1002, 0x1004}
CLOCK = reg(0x1038, 0x32)
G = {}


def run(which, nor, kw):
    kw, nor = dict(kw), bytearray(nor)
    image, sym = G[which]
    if which != 'vendor':
        nor[:IPL_ROOM] = image.ljust(IPL_ROOM, b'\xff')
    flash = f.Flash(nor, kw.pop('ident', p.W25Q128), kw.pop('sr', (0, 0, 0)), kw.pop('ear', 0))
    delay = {sym['delay_ticks']: 1} if sym else {IMI + image.index(DELAY_HEAD): 2}
    light = sym['ddr_done'] if sym else {n: a for a, n in steps(image).items()}['late']
    s = p.Soc(image, bond=kw.pop('bond', 0x10), dram_mb=128, nor=flash, delay=delay, **kw)
    return s.boot(sym['entry'] if sym else p.ENTRY, stops={UBOOT: 'U-Boot'}, light=light,
                  limit=20_000_000)


def check(job):
    name, which, nor, kw, want = job
    nor = nor.ljust(kw.pop('size', 0x1000000), b'\xff')
    entry = kw.pop('entry', None)
    vkw = {k: v for k, v in kw.items() if k != 'rx'}
    v, o, bad = run('vendor', nor, vkw), run(which, nor, kw), []
    if o.err != want[1] or want[0] not in ('any', v.err):
        bad.append('ended %s / %s' % (v.err, o.err))
    if want[1] == 'U-Boot' and not bad and \
            bytes(o.u.mem_read(UBOOT, len(G['uboot']))) != G['uboot']:
        bad.append('U-Boot in DRAM')
    # double-rate chips are read at single rate, see soc_nor_clock
    if entry is None and name.startswith('list'):
        entry = next(e for e in G['chips'] if f.ident(e) == kw['ident'])
        listed = True
    else:
        listed = False
    if entry and entry[0xF8] == 0xED:
        want = 'double rate'
    if want == ('U-Boot', 'U-Boot') and not bad:
        a, b = last(v.log), last(o.log)
        if entry and entry[0x2C] & 2:
            # the vendor asks SFDP for the read command its record already has
            a = {x: n for x, n in a.items() if x & ~3 != reg(0x100E, 0x50)}
        bad += sorted({'%04x.%02x %s/%s' % (x >> 9 & 0x7FFF, (x & 0x1FF) >> 2, a.get(x), b.get(x))
                       for x in set(a) | set(b)
                       if a.get(x) != b.get(x) and x >> 9 & 0x7FFF not in SCRATCH})
        if v.nor.ear != o.nor.ear:
            bad.append('upper half %s/%s' % (v.nor.ear, o.nor.ear))
        if entry and not listed and o.nor.sr != f.wanted_sr(entry, kw.get('sr', (0, 0, 0))):
            bad.append('status %s, not as the record says' % o.nor.sr)
        if v.nor.sr != o.nor.sr and not (entry and not listed and any(not x[2] for x in f.fields(entry))):
            bad.append('status %s/%s' % (v.nor.sr, o.nor.sr))
        clocks = [writes(x, lambda a: a == CLOCK) for x in (v, o)]
        if clocks[0][-1:] != clocks[1][-1:]:
            bad.append('flash clock %s/%s' % tuple(clocks))
    wrote = [x.nor.data[IPL_ROOM:] != nor[IPL_ROOM:] for x in (v, o)]
    if which == 'default' and wrote[1]:
        bad.append('the default build wrote flash')
    # behind the record the vendor writes zeros from its heap, openipl leaves the flash erased
    tail = slice(NRI + 0x400, NRI + 0x800)
    if wrote == [True, True] and not v.nor.data[tail].strip(b'\0\xff') and \
            not o.nor.data[tail].strip(b'\xff'):
        v.nor.data[tail] = o.nor.data[tail]
    # the vendor saves the record as tuned in this boot: the phase of double-rate reads, what SFDP says
    if entry and listed and (entry[0xF8] == 0xED or entry[0x2C] & 2):
        for at in TUNED:
            v.nor.data[NRI + 0x100 + at] = o.nor.data[NRI + 0x100 + at]
    if which != 'default' and name.startswith('list') and \
            v.nor.data[IPL_ROOM:] != o.nor.data[IPL_ROOM:]:
        bad.append('flash contents')
    return name, which, bad, (v.uart + b'\n-- ours --\n' + o.uart).decode('latin1'), wrote[0]


def jobs(nor, chips):
    ok, r, out = ('U-Boot', 'U-Boot'), random.Random(7), []

    def add(name, image=nor, want=ok, builds=('default',), **kw):
        out.extend((name, w, bytes(image), dict(kw), want) for w in builds)

    def table(e):
        n = bytearray(nor)
        n[NRI + 0x100:NRI + 0x100 + f.ENTRY] = f.sealed(e)
        return n

    add('stock', builds=('default', 'everything', 'nochain'))
    stock = bytes(nor[NRI + 0x100:NRI + 0x100 + f.ENTRY])
    listed = {f.ident(e) for e in f.entries(nor[LIST:LIST_END])}
    for i, e in enumerate(chips):
        size = max(struct.unpack_from('<I', e, 0x24)[0], 0x1000000)
        add('chip %s' % f.ident(e).hex(), table(e), builds=(('default', 'nochain')[i % 2],),
            entry=e, ident=f.ident(e), sr=[r.getrandbits(8) & 0xFE for _ in range(3)], size=size)
        if f.ident(e) in listed and f.ident(e) != f.ident(stock):
            add('list %s' % f.ident(e).hex(), builds=('default', 'nochain'), ident=f.ident(e),
                size=size)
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
    add('strap nand', strap=0x10, want=('any', 'halt'))

    n = struct.unpack_from('>I', nor, UBOOT_AT + 12)[0]
    ub = bytes(nor[UBOOT_AT:UBOOT_AT + 64 + n])

    def moved(recs):
        for x in recs:
            if bytes(x[:6]) == b'UBOOT\0':
                struct.pack_into('<I', x, 20, 0x70000)
        return recs
    x = f.parts(nor, moved)
    x[0x70000:0x70000 + len(ub)] = ub
    x[UBOOT_AT:UBOOT_AT + UBOOT_ROOM] = b'\xff' * UBOOT_ROOM
    add('partition moved', x)
    x = bytearray(nor)
    x[PNI:PNI + 0x1000] = b'\xff' * 0x1000
    add('no partition table', x, want=('halt', 'U-Boot'))
    x = bytearray(nor)
    x[UBOOT_AT + 0x100] ^= 1
    add('damaged U-Boot', x, want=('any', 'halt'))
    img = uimage(lzma.decompress(ub[64:]), 0, UBOOT, UBOOT)
    x = f.parts(nor, lambda recs: [struct.pack_into('<II', f.named(recs, b'UBOOT'), 20, 0x100000,
                                                    0x80000), recs][1])
    x[0x100000:0x100000 + len(img)] = img
    add('raw stored', x, want=('any', 'U-Boot'))
    add('serial', want=('any', 'U-Boot'), rx=ub, regs={reg(0x1004, 0x03): 0x1C06})
    return out


def setup(nor, build):
    n = struct.unpack_from('>I', nor, UBOOT_AT + 12)[0]
    G['uboot'] = lzma.decompress(nor[UBOOT_AT + 64:UBOOT_AT + 64 + n])
    G['chips'] = [bytes(e) for e in f.entries(nor[:LIST_END])]
    G['vendor'] = bytes(nor[:IPL_ROOM]), None
    for name, d in (('default', ''), ('everything', 'everything'), ('nochain', 'nochain')):
        at = os.path.join(build, d, 'ipl')
        if os.path.exists(at + '.bin'):
            G[name] = open(at + '.bin', 'rb').read(), symbols(at + '.elf')


def main():
    a = argparse.ArgumentParser()
    a.add_argument('nor')
    a.add_argument('build')
    a.add_argument('--jobs', type=int, default=4)
    a.add_argument('-v', action='store_true')
    a.add_argument('-k', default='')
    a = a.parse_args()
    nor = open(a.nor, 'rb').read().ljust(0x200000, b'\xff')
    chips = {f.ident(e): e for e in f.entries(nor[:LIST_END])}
    setup(nor, a.build)
    todo = [j for j in jobs(nor, list(chips.values())) if a.k in j[0] and j[1] in G]
    bad = 0
    with ProcessPoolExecutor(a.jobs, initializer=setup, initargs=(nor, a.build)) as ex:
        for name, which, why, uart, wrote in ex.map(check, todo):
            bad += bool(why)
            if why or a.v:
                print('%s (%s): %s%s' % (name, which, ', '.join(why) or 'ok',
                                         ' [vendor wrote flash]' if wrote else ''), flush=True)
            if a.v:
                print(uart)
    print('%u boots, %u chips, %u differ' % (len(todo), len(chips), bad))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

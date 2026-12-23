#!/usr/bin/env python3
"""nand_check.py VENDOR-DIR BUILD-DIR [-j N] [-k WORD] [--seeds N] [-v]

Boots infinity6c's NAND chain (VENDOR-DIR/infinity6c-nand-*.bin) and ours (BUILD-DIR/ipl.bin,
and BUILD-DIR/<options>/ipl.bin where present) in the board model and compares the partition
table each works with, the U-Boot pages each reads, the features set in the chip, and U-Boot.
"""
import argparse
import lzma
import os
import random
import struct
from concurrent.futures import ProcessPoolExecutor

import nand_image as I
from bootcheck import uimage
from nand_model import FLIPPED, LOST, RESERVED, WORN, Nand, NandBoard, Record
from profiles.infinity6c import Eyes

UBOOT, TABLE = 0x23E00000, 0xA0018000
CLOCK = (0x1F001C81, 0x1F2070C8)
V_HALT = (0xA000179C,)
B = I.BLOCK
G = {}


def layout(ipl=3, cust=3, uboot=8, groups=(1, 2), gap=0, spare=False):
    at, out = 10, [('CIS', 0, 1, 1, 0, 0, 10 * B)]
    for copy, group in enumerate(groups):
        for name, n in (('IPL', ipl), ('IPL_CUST', cust), ('UBOOT', uboot)):
            out.append((name, copy, len(groups) - 1 - copy, copy == 0, group, at * B, n * B))
            at += n
        at += gap
    out.append(('ENV', 0, 0, 1, 0, at * B, 2 * B))
    if spare:
        out.append(('BBM', 0, 0, 1, 0, (at + 2) * B, 4 * B))
    return out


def chip_of(job):
    raw = bytearray(G['list'][job['chip'] * 512:][:512])
    for at, v in job.get('patch', {}).items():
        raw[at:at + len(v)] = v
    r = Record(I.sni(raw))
    lay = job['layout']
    images = {('UBOOT', 0): G['uboot'], ('UBOOT', 1): G['uboot2'], 'UBOOT': 1,
              'IPL': G['ipl'], 'IPL_CUST': G['cust']}
    raw = r.raw if job.get('own', True) else b'\xff' * 0x200
    c = I.named(I.Chip(r.page, r.pages, r.blocks, job['bad']), raw, G['list'],
                I.new_table(lay), images, lay)
    return r, c


def scaled(lay, r):
    k = r.page * r.pages // B
    return [(*p[:5], p[5] * k, p[6] * k) for p in lay]


def boot(which, job, flash=None):
    r, c = chip_of(job)
    n = Nand(r, c.data, job['bad'], job.get('faults'))
    n.put_mark(0, 0xFF) if 0 not in job['bad'] else None
    if flash:
        n.data = {k: bytearray(v) for k, v in flash.items()}
    n.tear, n.worn = job.get('tear'), job.get('worn', ())
    b = NandBoard(G[which], n, soc_ecc=job.get('soc_ecc', False), eyes=Eyes(), dram_mb=128)
    b.thumb(G['cust'], 0x23400000)
    b.boot([UBOOT], limit=job.get("limit", 60_000_000))
    end = 'U-Boot' if b.err == hex(UBOOT) else 'halt'
    code = bytes(b.u.mem_read(UBOOT, len(G['code'])))
    copy = {G['code']: 0, G['code2']: 1}.get(code) if end == 'U-Boot' else None
    if end == 'U-Boot' and copy is None:
        end = 'garbage'
    table = bytes(b.u.mem_read(TABLE, 24 + 32 * len(job['layout'])))
    spans = []
    for i in range(struct.unpack_from('<I', table, 20)[0] // 32 if table[:8] == b'SSTARSEM' else 0):
        t = table[24 + 32 * i:]
        if t[:6] == b'UBOOT\0':
            spans.append((t[16], *struct.unpack_from('<II', t, 20)))
    pages = {}
    for e in n.log:
        if e[0] == 'read' and e[2] < r.page:
            for cp, at, size in spans:
                if at <= e[1] * r.page < at + size:
                    pages.setdefault(cp, {}).setdefault(e[1])
    return dict(end=end, copy=copy, table=table, pages={k: list(v) for k, v in pages.items()},
                regs=n.die_regs, wrong=[w for w in n.faulty], clock=[b.u.mem_read(a, 1)[0] for a in CLOCK],
                writes=[e for e in n.log if e[0] in ('erase', 'program')], flash=n.data, faults=n.faults,
                uart=b.uart.decode('latin1'), err=b.err)


def vendor_oversize(job, v, o):
    """Without groups the vendor leaves a U-Boot that starts late its size: into the next partition."""
    v, o = bytearray(v), bytearray(o)
    for i, (name, _c, _b, _a, group, at, size) in enumerate(job['layout']):
        p = 24 + 32 * i + 20
        (va, vs), (oa, osz) = struct.unpack_from('<II', v, p), struct.unpack_from('<II', o, p)
        if name == 'UBOOT' and not group and va == oa > at and vs == size and oa + osz == at + size:
            struct.pack_into('<I', v, p + 4, osz)
    return v[24:] == o[24:]


def check(job):
    name, v = job['name'], boot('vendor', job)
    out = []
    for build in G['builds']:
        o = boot(build, job)
        bad = []
        want = job.get('want')
        if want:
            if (o['end'], o['copy']) != want:
                bad.append('ours %s %s, not %s; vendor %s %s' % (o['end'], o['copy'], want,
                                                                 v['end'], v['copy']))
        elif (v['end'], v['copy']) != (o['end'], o['copy']):
            bad.append('vendor %s %s, ours %s %s' % (v['end'], v['copy'], o['end'], o['copy']))
        if not job.get('own_way'):
            if v['table'] != o['table'] and not vendor_oversize(job, v['table'], o['table']):
                bad.append('tables differ')
            if v['end'] == 'U-Boot' and v['pages'].get(v['copy']) != o['pages'].get(v['copy']):
                bad.append('pages differ: %s... %s...' % (str(v['pages'])[:200], str(o['pages'])[:200]))
            if v['regs'] != o['regs']:
                bad.append('features differ: %s %s' % (v['regs'], o['regs']))
            if v['clock'] != o['clock']:
                bad.append('clock differs: %s %s' % (v['clock'], o['clock']))
        if o['wrong']:
            bad.append('against the chip: %s (%d)' % (o['wrong'][0], len(o['wrong'])))
        if o['writes'] and build != 'writes':
            bad.append('writes the flash: %s' % (o['writes'][0],))
        out.append((name + ', ' + build, bad, v['uart'] + '\n----\n' + o['uart'] if bad else ''))
        # what the vendor's first boot leaves in the flash
        if v['end'] == 'U-Boot' and job.get('again', True):
            v2, o2 = boot('vendor', job, v['flash']), boot(build, job, v['flash'])
            bad = [] if (v2['end'] != 'U-Boot' and o2['end'] == 'U-Boot') or \
                (v2['copy'], v2['table'], v2['pages'].get(v2['copy'])) == \
                (o2['copy'], o2['table'], o2['pages'].get(v2['copy'])) else \
                ['vendor %s %s, ours %s %s' % (v2['end'], v2['copy'], o2['end'], o2['copy'])]
            out.append((name + ', ' + build + ', second boot', bad, o2['uart'] if bad else ''))
    return out


def ecc(kind):
    """A record whose ECC status needs a second register: 0x30 is the mask, 0x20 lost, 0x30 reserved."""
    at = 0x64 + 0x114
    second = struct.pack('<B3xI2B2H', 0x0F, 0xF0, 1, 0, 1, 0x30 if kind & 1 else 0x0F)
    return {at: bytes([1, kind, 0x30, 0x20, 0x30, 8]), at + 0x28: second}


def jobs(seeds):
    plain, records = layout(), len(G['list']) // 512

    def add(name, chip=1, lay=plain, bad=(), **kw):
        r = Record(G['list'][chip * 512:][:512])
        out.append(dict(name=name, chip=chip, layout=scaled(lay, r), bad=set(bad), **kw))
    out = []
    for i in range(records):
        r = Record(G['list'][i * 512:][:512])
        add('chip %d %s' % (i, r.name()), i, again=False)
        first = min(j for j in range(records) if Record(G['list'][j * 512:][:512]).ident == r.ident)
        if first == i:
            add('chip %d %s, record from the list' % (i, r.name()), i, own=False, again=False)
    for b in range(38):
        add('block %d bad' % b, bad=[b])
    for b in range(10, 37):
        add('blocks %d and %d bad' % (b, b + 1), bad=[b, b + 1])
    first = 16 * 64
    for level, word in ((FLIPPED, 'corrected'), (WORN, 'worn'), (RESERVED, 'reserved'), (LOST, 'lost')):
        for page in (0, 1, 70):
            add('U-Boot page %d %s' % (page, word), faults={first + page: level})
            for chip in (32, 53):
                add('U-Boot page %d %s, chip %d' % (page, word, chip), chip, faults={first + page: level})
        for page in (0, 1, 0x40, 0x41, 0x80, 0x180, 9 * 64 + 1):
            add('CIS page %x %s' % (page, word), faults={page: level})
            add('CIS page %x %s, record from the list' % (page, word), faults={page: level}, own=False)
        for kind, extra in (('threshold', 1), ('flips', 2), ('threshold, reserved', 0x81),
                            ('flips, reserved', 0x82), ('no second status', 0)):
            add('U-Boot page 5 %s, by %s' % (word, kind), 6, faults={first + 5: level}, patch=ecc(extra))
    add('both copies lost', faults={first: LOST, 30 * 64: LOST}, own_way=True, want=('halt', None))
    for ecc_kind, chip in ((0, 1), (0, 6)):
        add('SoC ECC, chip %d' % chip, chip, soc_ecc=True, patch={0x179: bytes([ecc_kind])})
        for level, page in ((FLIPPED, 3), (LOST, 3), (LOST, 0)):
            add('SoC ECC, chip %d, page %d level %d' % (chip, page, level), chip, soc_ecc=True,
                patch={0x179: bytes([ecc_kind])}, faults={first + page: level})
    add('SoC ECC, bad blocks', soc_ecc=True, bad=[10, 16, 18], patch={0x179: b'\0'})
    for seed in range(seeds):
        r = random.Random(seed)
        lay = layout(r.randint(1, 3), r.randint(1, 3), r.randint(2, 8),
                     r.choice([(1, 2), (0, 0), (1, 1), (1,), (0,)]), gap=r.randint(0, 2))
        bad = r.sample(range(38), r.randint(1, 6))
        add('seed %d' % seed, r.choice([1, 0, 6, 20, 18]), lay, bad)
    return out


def setup(vendor, build, only):
    def rd(f):
        with open(f, 'rb') as x:
            return x.read()
    p = os.path.join(vendor, 'infinity6c-nand-')
    G.update(vendor=rd(p + 'ipl.bin'), ipl=rd(p + 'ipl.bin'), cust=rd(p + 'ipl-cust.bin'),
             list=rd(p + 'sni-list.bin'), builds=[])
    for d, name in (('', 'ours'), ('continuous', 'continuous'), ('writes', 'writes')):
        f = os.path.join(build, d, 'ipl.bin')
        if os.path.exists(f) and (not only or name in only):
            G[name] = rd(f)
            G['builds'].append(name)
    for i, k in enumerate(('', '2')):
        G['code' + k] = random.Random(i).randbytes(200000)
        G['uboot' + k] = uimage(lzma.compress(G['code' + k], check=lzma.CHECK_CRC32), 3, 0, UBOOT)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('vendor')
    ap.add_argument('build')
    ap.add_argument('-j', type=int, default=4)
    ap.add_argument('-k', default='')
    ap.add_argument('--seeds', type=int, default=60)
    ap.add_argument('--builds', default='')
    ap.add_argument('-v', action='store_true')
    a = ap.parse_args()
    args = (a.vendor, a.build, [b for b in a.builds.split(',') if b])
    setup(*args)
    todo, failed, n = [j for j in jobs(a.seeds) if a.k in j['name']], 0, 0
    with ProcessPoolExecutor(a.j, initializer=setup, initargs=args) as ex:
        for res in ex.map(check, todo, chunksize=2):
            for name, bad, uart in res:
                n += 1
                failed += bool(bad)
                for x in bad:
                    print('%s: %s' % (name, x))
                if a.v and bad:
                    print(uart)
    print('%d checks, %d failed' % (n, failed))
    return failed != 0


if __name__ == '__main__':
    raise SystemExit(main())

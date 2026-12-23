#!/usr/bin/env python3
"""nand_writes.py VENDOR-DIR BUILD-DIR [-j N] [-k WORD]

A build with NAND_SCRUB (BUILD-DIR/writes/ipl.bin) on infinity6c's NAND: a U-Boot page that needed
correction is rewritten, the power fails at any write, blocks wear out. Our next boot has to come up
from the flash as it was left; on the backup if the power failed while a worn block's data moved on.
So has the vendor's after a boot that was not cut short, but where the table has a BBM partition:
its IPL_CUST loops for ever there. After a cut it is not asked: an erased block among those with the
chip's record makes the vendor's IPL erase the whole chip.
"""
import argparse
from concurrent.futures import ProcessPoolExecutor

import nand_check as C
from nand_model import FLIPPED, LOST


def image(flash, layout, pages=64):
    """U-Boot's bytes on copy 0, over blocks marked bad."""
    at, size = [p[5:7] for p in layout if p[0] == 'UBOOT' and p[1] == 0][0]
    out = b''
    for block in range(at // C.B, (at + size) // C.B):
        first = flash.get(block * pages)
        if first is None or first[2048] == 0xFF:
            out += b''.join(bytes(flash.get(block * pages + i, b'\xff' * 2048)[:2048])
                            for i in range(pages))
    return out


def run(job):
    first = C.boot('writes', job)
    bad = []
    if first['end'] != 'U-Boot':
        bad.append('first boot: ' + first['end'])
    if first['wrong']:
        bad.append('against the chip: ' + first['wrong'][0])
    after = dict(job, faults=first['faults'], tear=None, worn=job.get('worn', ()))
    boots = [('ours again', 'writes')]
    if job.get('tear') is None and all(p[0] != 'BBM' for p in job['layout']):
        boots.append(('vendor after it', 'vendor'))
    writes = []
    for name, build in boots:
        n = C.boot(build, dict(after), first['flash'])
        if n['end'] != 'U-Boot':
            bad.append('%s: %s' % (name, n['end']))
        if build == 'writes':
            writes, second = n['writes'], n
    third = C.boot('writes', dict(after, faults=second['faults']), second['flash'])
    if third['end'] == 'U-Boot' and third['writes']:
        third = C.boot('writes', dict(after, faults=third['faults']), third['flash'])
    if third['end'] != 'U-Boot' or third['writes']:
        bad.append('settled boot: %s, %d writes' % (third['end'], len(third['writes'])))
    whole = image(third['flash'], job['layout']).startswith(C.G['uboot'])
    if not whole and not (job.get('worn') and job.get('tear') is not None and third['copy'] == 1):
        bad.append('copy 0 is not whole')
    if 'touched' in job and bool(first['writes']) != job['touched']:
        bad.append('%d writes at the first boot' % len(first['writes']))
    return job['name'], bad, len(first['writes']), len(writes), third['copy'], first['uart']


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('vendor')
    ap.add_argument('build')
    ap.add_argument('-j', type=int, default=4)
    ap.add_argument('-k', default='')
    ap.add_argument('-v', action='store_true')
    a = ap.parse_args()
    C.setup(a.vendor, a.build, ['writes'])
    if 'writes' not in C.G['builds']:
        raise SystemExit('no writes/ipl.bin in ' + a.build)
    lay = C.layout(3, 3, 4, spare=True)
    at = [p[5] for p in lay if p[0] == 'UBOOT'][0] // C.B
    bbm = [p[5] for p in lay if p[0] == 'BBM'][0] // C.B
    page = at * 64
    jobs = []

    def add(name, **kw):
        jobs.append(dict(dict(name=name, chip=0, layout=lay, bad=set(), faults={page + 3: FLIPPED},
                              limit=100_000_000), **kw))
    add('nothing to do', faults={})
    add('one page corrected', touched=True)
    add('pages of two blocks corrected', faults={page + 3: FLIPPED, page + 70: FLIPPED})
    add('a page lost', faults={page + 3: LOST})
    add('the block wears out', worn=(at,))
    add('the last spare block is worn', worn=(bbm + 3,))
    add('all spare blocks are bad', bad=set(range(bbm, bbm + 4)))
    add('bad block in the copy', bad={at + 1})
    few = C.layout(3, 3, 4)
    for name, bad in (('', ()), (', bad blocks', (1, 4, at + 1))):
        add('no spare blocks' + name, layout=few, bad=set(bad))
        for tear in range(0, 8, 1 if bad else 3):
            add('no spare blocks%s, power fails at write %d' % (name, tear), layout=few,
                bad=set(bad), tear=tear)
    add('record from the list', layout=few, own=False)
    for tear in range(0, 24, 5):
        add('record from the list, power fails at write %d' % tear, layout=few, own=False, tear=tear)
    for tear in (*range(0, 12), *range(12, 480, 13)):
        add('power fails at write %d' % tear, tear=tear)
    for tear in (150, 300, 420):
        add('power fails at write %d, the block wears out' % tear, tear=tear, worn=(at,))
    jobs = [j for j in jobs if a.k in j['name']]
    failed = 0
    with ProcessPoolExecutor(a.j, initializer=C.setup,
                             initargs=(a.vendor, a.build, ['writes'])) as ex:
        for name, bad, n, again, copy, uart in ex.map(run, jobs):
            failed += bool(bad)
            if bad or a.v:
                print('%s: %d writes, then %d, copy %s: %s' % (name, n, again, copy, bad or 'ok'))
            if a.v and bad:
                print(uart)
    print('%d checks, %d failed' % (len(jobs), failed))
    return failed != 0


if __name__ == '__main__':
    raise SystemExit(main())

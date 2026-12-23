#!/usr/bin/env python3
"""infinity6_builds.py --soc infinity6b0|infinity6 --vendor DIR --build DIR [--runs N] [-v]

compare.py against every vendor build of the family, each with the packages it knows and
the rules of its profile, and what compare.py does not start: DDR trims at their limits,
packages without settings, the return from suspend (with --resume BUILD, made with RESUME=1).
"""
import argparse
import glob
import hashlib
import importlib
import os
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare import events, name, one, symbols


def ours(p, image, sym, bond, **kw):
    return p.Soc(image, bond=bond, delay=sym['delay_ticks'], stop=sym['ddr_done'],
                 **kw).run(p.STACK, sym['entry'])


def theirs(p, image, bond, **kw):
    return p.Soc(image, bond=bond, **kw).run(p.STACK, p.VENDOR_ENTRY)


def differs(what, a, b):
    if a == b and a:
        return 0
    i = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
    print('%s: %u vs %u events, at %u: %s, ours %s' %
          (what, len(a), len(b), i, [name(x) for x in a[i:i + 3]], [name(x) for x in b[i:i + 3]]))
    return 1


def trims(p, vendor, image, sym):
    """All 5-bit codes and steps: the vendor's sum wraps from 31 to 0, ours stops at 31."""
    bad = wraps = 0
    for step in range(8):
        for code in (0, 2, 14, 28, 30):
            fuses = [0] * 0x30
            fuses[9] = fuses[0xB] = 0x8000 | step << 12
            regs = {a: code | (code + 1) << 8 for a in p.TRIMS}
            v = theirs(p, vendor, 5, efuse=fuses, regs=regs)
            o = ours(p, image, sym, 5, efuse=fuses, regs=regs)
            for a in p.TRIMS:
                for shift, was in ((0, code), (8, code + 1)):
                    x, y = (s.peek(a) >> shift & 0x1F for s in (v, o))
                    want = was + (0, -1, -2, -3, 0, 1, 2, 3)[step]
                    if want > 31:
                        wraps += 1
                        bad += y != 31 or x != want - 32
                    else:
                        bad += x != y or x != max(want, 0)
    print('trims: %u wrong, %u where the vendor wraps' % (bad, wraps))
    return bad


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--soc', default='infinity6b0')
    a.add_argument('--vendor', required=True)
    a.add_argument('--build', required=True)
    a.add_argument('--resume')
    a.add_argument('--runs', type=int, default=20)
    a = a.parse_args()
    p = importlib.import_module('profiles.' + a.soc)
    def built(d):
        return open(d + '/ipl.bin', 'rb').read(), symbols(d + '/ipl.elf')

    bad = 0
    for f in sorted(glob.glob(a.vendor + '/ipl-*.bin')):
        vendor = open(f, 'rb').read()
        known = p.BUILDS.get(hashlib.md5(vendor).hexdigest())
        if not known or known[0] not in p.RULES:
            print('%s: not compared' % os.path.basename(f))
            continue
        image, sym = built('-'.join(filter(None, (a.build, p.VARIANT.get(known[0])))))
        rmw = set()
        for bond in p.PROBE_PACKAGES:
            s = theirs(p, vendor, bond, **p.probe())
            rmw |= {x[2] & ~3 for x in s.log if x[0] == 'R'}
        rmw = {x for x in rmw if p.randomise(x)}
        packages = [b for b in p.PACKAGES if b not in p.MISSING.get(known[0], ())]
        jobs = [(a.soc, vendor, image, sym, b, s, rmw, False)
                for b in packages for s in range(a.runs)]
        total = wrong = 0
        with ProcessPoolExecutor(max_workers=8) as ex:
            for r in ex.map(one, jobs, chunksize=4):
                total += r[2]
                if r[4] is None and r[11]:
                    continue
                wrong += 1
                if wrong <= 2:
                    print('  package %02x seed %u: %u vs %u events, at %s (%s, %s)' % r[:7])
                    print('    vendor:', ' | '.join(r[7]))
                    print('    ours:  ', ' | '.join(r[8]))
        print('%s: packages %s, %u runs, %u events, %u mismatches, %u registers randomised' %
              (known[0], ' '.join('%02x' % x for x in packages), len(jobs), total, wrong, len(rmw)))
        bad += wrong
        if known[0] == p.REFERENCE:
            bad += trims(p, vendor, image, sym)
            if a.resume:
                r, rs = built(a.resume)
                n = 0
                for bond in packages:
                    for pm in (0, 0x8000):
                        regs = {p.MARK: 0xBABE, p.MARK - 0x24: pm, p.at(0x000E, 0x3B): 0,
                                p.at(0x000E, 0x3C): 0x6000, p.at(0x000E, 0x22): 0xFFFF,
                                p.at(0x000E, 0x1C): 0xFFFF, p.at(0x000F, 4): 0xFFFE}
                        v = theirs(p, vendor, bond, regs=dict(regs))
                        o = ours(p, r, rs, bond, regs=dict(regs))
                        n += differs('resume %02x %x' % (bond, pm), events(v), events(o))
                        if not pm:
                            n += '60000000' not in str(v.pc()) or v.pc() != o.pc()
                print('resume: %u runs, %u mismatches' % (2 * len(packages), n))
                bad += n
    image, sym = built(a.build)
    unknown = [b for b in range(64) if b not in p.PACKAGES]
    quiet = [b for b in unknown if ours(p, image, sym, b, limit=60000).err == 'stop']
    print('packages without DRAM settings: %u halt, %u do not' %
          (len(unknown) - len(quiet), len(quiet)))
    sys.exit(bool(bad + len(quiet)))


if __name__ == '__main__':
    main()

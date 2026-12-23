#!/usr/bin/env python3
"""Compare the ordered register writes and delays of openipl with a vendor IPL.

compare.py VENDOR.bin [--soc FAMILY] [--build DIR] [--runs N] [--stress N] [-v]

What a family's chips need to run is in profiles/<family>.py.
"""
import argparse
import importlib
import os
import re
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))


def symbols(elf):
    out = subprocess.run(['arm-linux-gnueabihf-nm', elf], capture_output=True,
                         text=True, check=True).stdout
    return {n: int(a, 16) & ~1 for a, n in re.findall(r'^(\w+) \w (\w+)$', out, re.M)}


def events(soc):
    return [x for x in soc.log if x[0] != 'R']


def name(x):
    if x[0] == 'D':
        return 'delay %u' % x[3]
    o = x[2] - 0x1F000000
    return 'w%u %04x.%02x+%u = %x' % (8 * x[1], o >> 9, (o & 0x1FF) >> 2, o & 3, x[3])


def one(job):
    soc, vendor, ours, sym, package, seed, rmw, stress = job
    p = importlib.import_module('profiles.' + soc)
    kw = p.stress_scenario(seed) if stress else p.scenario(package, seed, rmw)
    v = p.Soc(vendor, bond=package, delay=p.VENDOR_DELAYS,
              stop=getattr(p, 'VENDOR_STOP', None), **kw).run(p.STACK, p.VENDOR_ENTRY)
    o = p.Soc(ours, bond=package, delay=sym['delay_ticks'], stop=sym['ddr_done'],
              **kw).run(p.STACK, sym['entry'])
    ev, eo = events(v), events(o)
    end = v.err in p.VENDOR_END and o.err == 'stop'
    if stress and ev != eo and p.tolerated(ev, eo, v.uart.decode('latin1')):
        return (package, seed, len(ev), len(eo), -1, v.err, o.err, [], [], '', '', end)
    where = next((i for i, (a, b) in enumerate(zip(ev, eo)) if a != b), None)
    if where is None and len(ev) != len(eo):
        where = min(len(ev), len(eo))
    cut = slice(max(0, (where or 0) - 3), (where or 0) + 4)
    return (package, seed, len(ev), len(eo), where, v.err, o.err,
            [name(x) for x in ev[cut]], [name(x) for x in eo[cut]],
            v.uart.decode('latin1'), o.uart.decode('latin1'), end)


def main():
    a = argparse.ArgumentParser()
    a.add_argument('vendor')
    a.add_argument('--soc', default='infinity6c')
    a.add_argument('--build')
    a.add_argument('--runs', type=int, default=10)
    a.add_argument('--stress', type=int, default=120)
    a.add_argument('-v', action='store_true')
    a = a.parse_args()
    p = importlib.import_module('profiles.' + a.soc)
    build = a.build or 'build/' + a.soc
    vendor, ours = open(a.vendor, 'rb').read(), open(build + '/ipl.bin', 'rb').read()
    sym = symbols(build + '/ipl.elf')
    rmw = set()
    for package in p.PROBE_PACKAGES:
        s = p.Soc(vendor, bond=package, **p.probe()).run(p.STACK, p.VENDOR_ENTRY)
        rmw |= {x[2] & ~3 for x in s.log if x[0] == 'R'}
    rmw = {x for x in rmw if p.randomise(x)}
    jobs = [(a.soc, vendor, ours, sym, b, s, rmw, False)
            for b in p.PACKAGES for s in range(a.runs)]
    if hasattr(p, 'stress_scenario'):
        jobs += [(a.soc, vendor, ours, sym, p.PACKAGES[s % len(p.PACKAGES)], s, None, True)
                 for s in range(a.stress)]
    bad = p.extra_checks(vendor, ours, sym) if hasattr(p, 'extra_checks') else 0
    total = clamped = 0
    with ProcessPoolExecutor(max_workers=8) as ex:
        for r in ex.map(one, jobs, chunksize=4):
            total += r[2]
            clamped += r[4] == -1
            if r[4] in (None, -1) and r[11]:
                continue
            bad += 1
            if bad <= (50 if a.v else 3):
                print('package %02x seed %u: %u vs %u events, first difference at %s'
                      ' (vendor ended %s, ours %s)' % r[:7])
                print('  vendor:', ' | '.join(r[7]))
                print('  ours:  ', ' | '.join(r[8]))
                print('  vendor uart:', repr(r[9][-160:]))
                print('  our uart:   ', repr(r[10][-160:]))
    print('%s: %u runs, %u events, %u mismatches; %u registers randomised; '
          '%u stress runs differ only where the vendor overflows a field' %
          (a.soc, len(jobs), total, bad, len(rmw), clamped))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

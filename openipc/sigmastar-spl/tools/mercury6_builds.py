#!/usr/bin/env python3
"""Compare openipl's four mercury6 DDR sets with the vendor builds they follow.

mercury6_builds.py VENDOR.bin... [--out DIR] [--runs N] [--stress N] [--resume] [--config C] [-v]

Each image's build is read from it.
"""
import argparse
import os
import re
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare import events, name, symbols  # noqa: E402
from profiles import mercury6 as p  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JOBS = 4


def one(job):
    nr, vendor, ours, sym, delay, package, seed, kw = job
    v = p.Soc(vendor, bond=package, delay=delay, **kw).run(p.STACK, p.VENDOR_ENTRY)
    whole = kw.get('whole')
    o = p.Soc(ours, bond=package, delay=sym['delay_ticks'],
              stop=None if whole else sym['ddr_done'], **kw).run(p.STACK, sym['entry'])
    ev, eo = events(v), events(o)
    if whole:
        ev, eo = ([x for x in e if not p.left_out(x, nr)] for e in (ev, eo))
    ended = v.err == o.err == 'ready' if whole else \
        v.err in p.VENDOR_END and o.err == 'stop'
    loose = p.tolerated(ev, eo, v.uart.decode('latin1')) if ev != eo else 0
    at = next((i for i, (a, b) in enumerate(zip(ev, eo)) if a != b), min(len(ev), len(eo)))
    cut = slice(max(0, at - 3), at + 4)
    return (package, seed, len(ev), len(eo), at, ended, ev == eo, loose, v.err, o.err,
            [name(x) for x in ev[cut]], [name(x) for x in eo[cut]],
            v.uart.decode('latin1')[-160:], o.uart.decode('latin1')[-160:])


def main():
    a = argparse.ArgumentParser()
    a.add_argument('vendor', nargs='+')
    a.add_argument('--out', default=ROOT + '/build/mercury6-sets')
    a.add_argument('--runs', type=int, default=12)
    a.add_argument('--stress', type=int, default=60)
    a.add_argument('--resume', action='store_true')
    a.add_argument('--config', default='')
    a.add_argument('-v', action='store_true')
    a = a.parse_args()
    failed = 0
    for path in a.vendor:
        vendor = open(path, 'rb').read()
        ver = next((v for v in p.BUILDS if v[1:] in vendor or v in vendor), None)
        if not ver:
            print('%s: unknown build' % path)
            failed += 1
            continue
        nr, delay, packages, sizes, accepted = p.BUILDS[ver]
        if a.resume and nr:
            print('%s: no such resume path' % ver.decode())
            continue
        config = 'DDR_SET=%d RESUME=%d %s' % (nr, a.resume, a.config)
        out = a.out + '/' + re.sub(r'[^\w=]+', '-', config.strip())
        subprocess.run(['make', '-s', '-C', ROOT, 'SOC=mercury6', 'OUT=' + os.path.abspath(out),
                        'CONFIG=' + config], check=True, stdout=subprocess.DEVNULL)
        ours, sym = open(out + '/ipl.bin', 'rb').read(), symbols(out + '/ipl.elf')
        rmw = set()
        for b in packages:
            s = p.Soc(vendor, bond=b, resume=a.resume, delay=delay, **p.probe())
            s = s.run(p.STACK, p.VENDOR_ENTRY)
            rmw |= {x[2] & ~3 for x in s.log if x[0] == 'R'}
        rmw = {x for x in rmw if p.randomise(x)}
        jobs = [(nr, vendor, ours, sym, delay, b, s,
                 dict(p.scenario(b, s, rmw, sizes, True), resume=a.resume))
                for b in packages for s in range(a.runs)]
        if b'autoK R' in vendor and not a.resume:
            jobs += [(nr, vendor, ours, sym, delay, 0x27, s, p.stress_scenario(s))
                     for s in range(a.stress)]
        jobs += [(nr, vendor, ours, sym, delay, b, s,
                  dict(p.scenario(b, s, rmw, sizes, True), silent=silent, resume=a.resume))
                 for b in packages for s in (0, 1) for silent in ('wide', 'late')
                 if silent == 'late' or b == p.EXTERNAL]
        jobs += [(nr, vendor, ours, sym, delay, b, s, dict(p.whole_scenario(b, s, accepted), resume=a.resume))
                 for b in packages for s in range(6)]
        bad = p.extra_checks(vendor, ours, sym) if nr == 0 else 0
        loose = total = 0
        with ProcessPoolExecutor(JOBS) as ex:
            for r in ex.map(one, jobs, chunksize=4):
                total += r[2]
                if r[5] and (r[6] or r[7]):
                    loose += not r[6]
                    continue
                bad += 1
                if bad <= (50 if a.v else 3):
                    print('package %02x seed %u: %u vs %u events, first difference at %u'
                          ' (vendor ended %s, ours %s)' % (r[:5] + r[8:10]))
                    print('  vendor:', ' | '.join(r[10]))
                    print('  ours:  ', ' | '.join(r[11]))
                    print('  vendor uart:', repr(r[12]))
                    print('  our uart:   ', repr(r[13]))
        failed += bad
        print('%s set %d%s: %u runs, %u events, %u mismatches, %u where the vendor gives '
              'up or overflows; %u registers randomised%s' %
              (ver.decode(), nr, ' resume' if a.resume else '', len(jobs), total, bad,
               loose, len(rmw),
               '' if nr in p.OWN_GIC else '; GIC not compared'))
    sys.exit(bool(failed))


if __name__ == '__main__':
    main()

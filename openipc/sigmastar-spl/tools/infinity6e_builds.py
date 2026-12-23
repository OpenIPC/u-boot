#!/usr/bin/env python3
"""Build the options that follow each vendor build of infinity6e's IPL, and compare them.

infinity6e_builds.py VENDOR_DIR SHIPPED.bin [--runs N] [--stress N] [--only NAME]

VENDOR_DIR holds the SDK's builds as ipl-<md5>.bin; SHIPPED.bin is the one OpenIPC ships.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
FAST = 'HW_REV=0 FAST_INIT=1 '
BUILDS = [
    ('shipped', ''),
    ('f10807a5', 'HW_REV=2'),
    ('06d60dc8', 'HW_REV=2 DDR_X8=1'),
    ('87961eb8', 'HW_REV=2 DDR_RATE=2133'),
    ('4219564c', 'HW_REV=2 DDR_RATE=2133 DDR_X8=1'),
    ('d36a9d88', 'HW_REV=2 DDR_RATE=1200'),
    ('54dcf341', 'HW_REV=2 DDR_RATE=1200 DDR_X8=1'),
    ('a3cfdb11', 'HW_REV=2 DDR_BOARD=1'),
    ('89226557', 'HW_REV=2 DDR_BOARD=1'),
    ('598c5250', 'HW_REV=1 DDR_RATE=2133 DDR_BOARD=1'),
    ('0f851213', 'HW_REV=2 DDR_SPREAD=1'),
    ('bf498527', 'HW_REV=2 MIU_468=1'),
    ('a1e0e796', 'HW_REV=2 CPU_JTAG=0'),
    ('bcda12a3', 'HW_REV=2 PM_TRIM=1'),
    ('4df31df3', 'HW_REV=2 RESUME=1'),
    ('c5791f5a', 'HW_REV=1 CPU_JTAG=0 RESUME=1'),
    ('5fc350b4', 'HW_REV=2'),
    ('87ac4826', 'HW_REV=2'),
    ('f0a98d30', 'HW_REV=0'),
    ('edba1b02', FAST),
    ('3396ed61', FAST),
    ('133f8e71', FAST),
    ('54eb0831', FAST),
    ('59340c44', FAST),
    ('31f9dc17', FAST + 'USB_RESUME=1'),
    ('4287fa73', FAST + 'DDR_RATE=1200 DDR_X8=1'),
    ('9b1802fc', 'HW_REV=1 FAST_INIT=1 DDR_RATE=2133 DDR_BOARD=2'),
    ('f68baee8', 'HW_REV=1 FAST_INIT=1 DDR_RATE=2133 DDR_X8=1'),
    ('46f0b9a2', 'HW_REV=0 FAST_INIT=2 DDR_BOARD=2'),
    ('dcad3640', 'HW_REV=0 FAST_INIT=2 DDR_BOARD=2'),
]


def one(job):
    name, config, image, tmp, runs, stress = job
    if re.search('HW_REV=[01]', config):
        stress = 0      # no one-chip test, second sizing or BIST retry in these
    out = os.path.join(tmp, name)
    r = subprocess.run(['make', '-s', 'SOC=infinity6e', 'OUT=' + out, 'CONFIG=' + config],
                       cwd=os.path.dirname(HERE), capture_output=True, text=True)
    if r.returncode:
        return name, config, 1, r.stderr
    # the two fast lines stop on any disabled block, the others only on bit 7
    env = dict(os.environ, FUSE_OFF_MASK='0x0F' if 'FAST_INIT=2' in config else '0x7F')
    r = subprocess.run([sys.executable, os.path.join(HERE, 'compare.py'), image,
                        '--soc', 'infinity6e', '--build', out, '--runs', str(runs),
                        '--stress', str(stress)], capture_output=True, text=True, env=env)
    return name, config, r.returncode, r.stdout + r.stderr


def main():
    p = argparse.ArgumentParser()
    p.add_argument('vendor')
    p.add_argument('shipped')
    p.add_argument('--runs', type=int, default=20)
    p.add_argument('--stress', type=int, default=40)
    p.add_argument('--only', action='append')
    a = p.parse_args()
    bad = 0
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(1) as ex:
        jobs = [(n, c, a.shipped if n == 'shipped' else
                 os.path.join(a.vendor, 'ipl-%s.bin' % n), tmp, a.runs, a.stress)
                for n, c in BUILDS if not a.only or n in a.only]
        for name, config, code, text in ex.map(one, jobs):
            bad += bool(code)
            lines = text.strip().splitlines()
            print('%s %s [%s] %s' % ('FAIL' if code else 'ok  ', name, config.strip(), lines[-1]))
            if code:
                print('\n'.join('     ' + x[:700] for x in lines[:15]))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

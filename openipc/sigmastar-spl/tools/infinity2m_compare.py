#!/usr/bin/env python3
"""infinity2m_compare.py VENDOR_DIR WORK_DIR [--runs N]

compare.py for every IPL build of infinity2m, each against a build of ours with the matching
options: the default one for the packages each line was sold with, DDR_SET=n for the others.
"""
import argparse
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(HERE)
SDK, XM, NVR = '1d 1e', '1b 1d 1e 1f', '1d 1e 1f'
JOBS = [  # image, line, packages, options of ours
    ('ipl-bab18396.bin', 'sdk', SDK, ''),
    ('ipl-d7dcee1f.bin', 'xm', '1b', ''),
    ('ipl-3f9b8075.bin', 'nvr', '1f', ''),
    ('ipl-d7dcee1f.bin', 'xm', XM, 'DDR_SET=2'),
    ('ipl-3f9b8075.bin', 'nvr', NVR, 'DDR_SET=3'),
    ('ipl-9b2c8ce3.bin', 'sdk', SDK, 'AUTH=1'),
    ('ipl-00b3b8a9.bin', 'sdk', SDK, 'AUTH=1'),
    ('ipl-91247df3.bin', 'sdk', SDK, 'AUTH=1 CPU_MHZ=1200'),
    ('ipl-f51618ac.bin', 'sdk', SDK, 'BIST=0'),
    ('ipl-0ba44300.bin', 'sdk', SDK, 'BIST=0 AUTH=1'),
    ('ipl-e1c3aa4f.bin', 'sdk', SDK, 'BIST=0 AUTH=1'),
    ('ipl-7d405144.bin', 'sdk', SDK, 'BIST=0 AUTH=1 CPU_MHZ=1200'),
    ('ipl-feb8da34.bin', 'sdk', SDK, 'BIST=0 AUTH=1 CPU_MHZ=1200'),
]


def main():
    p = argparse.ArgumentParser()
    p.add_argument('vendor')
    p.add_argument('work')
    p.add_argument('--runs', type=int, default=40)
    p.add_argument('--first', type=int, default=len(JOBS), help='only the first N builds')
    a = p.parse_args()
    jobs = JOBS[:a.first]

    def build(config):
        out = os.path.join(os.path.abspath(a.work), 'cmp-' + (config or 'default')
                           .replace('=', '').replace(' ', '-'))
        subprocess.run(['make', '-s', 'SOC=ssd202d', 'OUT=' + out, 'CONFIG=' + config],
                       cwd=TOP, check=True, stdout=subprocess.DEVNULL)
        return out

    with ThreadPoolExecutor(4) as ex:
        configs = sorted({j[3] for j in jobs})
        builds = dict(zip(configs, ex.map(build, configs)))
    bad = 0
    for image, line, bonds, config in jobs:
        r = subprocess.run([sys.executable, os.path.join(HERE, 'compare.py'),
                            os.path.join(a.vendor, image), '--soc', 'infinity2m', '--build',
                            builds[config], '--runs', str(a.runs), '--stress', '0'],
                           env=dict(os.environ, LINE=line, BONDS=bonds),
                           capture_output=True, text=True)
        bad += bool(r.returncode)
        print('%s %s [%s] %s:' % (image, line, bonds, config or 'default'))
        print('  ' + (r.stdout + r.stderr[-800:]).strip().replace('\n', '\n  '), flush=True)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

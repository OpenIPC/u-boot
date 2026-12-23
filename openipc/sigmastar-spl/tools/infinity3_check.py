#!/usr/bin/env python3
"""Compare openipl with every vendor IPL of infinity3: infinity3_check.py VENDOR_DIR [--runs N].

VENDOR_DIR holds ipl-<md5>.bin. Each vendor build has its own DDR_SET, and those for one
package a fixed DDR_TYPE; openipl is built to match, with RESUME=1 so that wake-ups are
compared too.
"""
import argparse
import os
import subprocess
import sys

IMAGES = {
    'gd156225-qfn64': 'ipl-86927f94.bin', 'gd156225-ext': 'ipl-4a6cddf1.bin',
    'gd156225-efuse': 'ipl-4d40cf3a.bin', 'gbf16da4-qfn64': 'ipl-df0d1b68.bin',
    'gbf16da4-efuse': 'ipl-b21a9c73.bin', 'g125032b-efuse': 'ipl-3e586147.bin',
    'g0c706bb-qfn64': 'ipl-a24cd9d8.bin',
    'gfe85e62-efuse': 'ipl-d798a66d.bin',
}
SETS = ['gd156225', 'gbf16da4', 'g125032b', 'g0c706bb', 'gfe85e62']
TYPES = {'qfn64': 0x01, 'ext': 0x32}


def main():
    p = argparse.ArgumentParser()
    p.add_argument('vendor')
    p.add_argument('--runs', type=int, default=6)
    p.add_argument('--only')
    a = p.parse_args()
    here = os.path.dirname(os.path.abspath(__file__))
    top = os.path.dirname(here)
    bad = 0
    for name, image in IMAGES.items():
        if a.only and a.only != name:
            continue
        version, kind = name.split('-')
        config = 'RESUME=1 DDR_SET=%d' % SETS.index(version)
        if kind in TYPES:
            config += ' DDR_TYPE=%#x' % TYPES[kind]
        out = 'build/infinity3-check/' + name
        subprocess.run(['make', '-s', '-C', top, 'SOC=infinity3', 'OUT=' + out, 'CONFIG=' + config],
                       check=True, stdout=subprocess.DEVNULL)
        print(name, flush=True)
        runs = a.runs if kind == 'efuse' else 8 * a.runs
        bad += subprocess.run([sys.executable, here + '/compare.py', os.path.join(a.vendor, image),
                               '--soc', 'infinity3', '--build', os.path.join(top, out),
                               '--runs', str(runs)],
                              env=dict(os.environ, VENDOR_BUILD=name, RESUME='1')).returncode != 0
    print('%d vendor builds differ' % bad)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

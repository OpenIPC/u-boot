#!/usr/bin/env python3
"""ifliegen_calls.py NOR.bin --qemu QEMU [--out DIR]: what the secure monitor answers.

Starts ifliegen_calls.c in place of U-Boot, behind the vendor's chain and behind ours, and
compares the answers of all its calls.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ifliegen_bootcheck as bc  # noqa: E402
from bootcheck import uimage  # noqa: E402
from ifliegen_systems import ROOT, UBOOT, build, no_tfa, with_ipl  # noqa: E402
from sd_qemu import run  # noqa: E402


def program(out, cross, *flags):
    elf, raw = (os.path.join(out, 'calls%d.%s' % (len(flags), x)) for x in ('elf', 'bin'))
    subprocess.run([cross + 'gcc', '-O1', '-marm', '-march=armv7-a', '-mfloat-abi=soft', '-ffreestanding',
                    '-fno-pic', '-nostdlib', '-static', '-no-pie', '-Wall', '-Werror', '-Wl,--build-id=none',
                    '-Wl,-Ttext=0x%x' % (UBOOT + 0x100), '-Wl,--section-start=.start=0x%x' % UBOOT, *flags,
                    '-o', elf, os.path.join(ROOT, 'tools/ifliegen_calls.c')], check=True)
    subprocess.run([cross + 'objcopy', '-O', 'binary', elf, raw], check=True)
    with open(raw, 'rb') as f:
        return uimage(f.read().ljust(0x3000, b'\0'), 0, UBOOT, UBOOT)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    p.add_argument('nor')
    p.add_argument('--qemu', default='qemu-system-arm')
    p.add_argument('--cross', default='arm-linux-gnueabihf-')
    p.add_argument('--out', default='build/ifliegen-calls')
    a = p.parse_args()
    os.makedirs(a.out, exist_ok=True)
    with open(a.nor, 'rb') as f:
        nor = f.read()[:0x1000000].ljust(0x1000000, b'\xff')

    def one(x):
        flags, change = x
        img, n = program(a.out, a.cross, *flags), bytearray(nor)
        n[bc.UBOOT_AT:bc.UBOOT_AT + len(img)] = img
        with tempfile.NamedTemporaryFile() as f:
            f.write(change(bytes(n)))
            f.flush()
            return run(a.qemu, ['-M', 'ssc034a,flash-file=' + f.name], None, (), rb'<done 0>|<not|<came', 60)
    ipl = build(a.out, '')
    with ThreadPoolExecutor(2) as ex:
        texts = list(ex.map(one, (((), lambda n: n), (('-DOURS',), lambda n: with_ipl(no_tfa(n), ipl)))))
    theirs, ours = (re.findall(r'<(?!woken|done)[^>]*>', t) for t in texts)
    woken = re.findall(r'<woken [^>]*>', texts[1])
    bad = [x for x in zip(theirs, ours) if x[0] != x[1]]
    for x in bad[:20]:
        print('vendor %s\nours   %s' % x)
    # ours starts the second core twice more
    ok = not bad and len(ours) == len(theirs) + 2 and len(theirs) > 200 and \
        woken == ['<woken 00001234 00000000>'] and all('<done 0>' in t for t in texts)
    if not ok:
        print(len(theirs), len(ours), woken, *(repr(t[-300:]) for t in texts), sep='\n')
    print('%d answers, %d differ: %s' % (len(theirs), len(bad), 'ok' if ok else 'FAILED'))
    sys.exit(not ok)


if __name__ == '__main__':
    main()

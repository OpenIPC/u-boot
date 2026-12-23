#!/usr/bin/env python3
"""iford_systems.py NOR.bin VENDOR-DIR --qemu QEMU [--out DIR] [-k REGEX] [-v]

Starts a small program (iford_probe.S) in place of Linux and of an RTOS on the other core, from the
partitions KERNEL, RTOS, RAMDISK and MISC_RTOS. Each prints the state it is entered in and sums of
its tags and of the two other images. The vendor's dual-OS chain and ours have to give the same.
QEMU starts the second core at the address in the mailbox itself: neither monitor runs on it.
NOR.bin is one for ssc029b.
"""
import argparse
import lzma
import os
import re
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ifado_bootcheck as f  # noqa: E402
from bootcheck import named, uimage  # noqa: E402
from infinity6c_fastboot import body, environment  # noqa: E402
from sd_qemu import run  # noqa: E402

LINUX, RTOS, LOW, INITRD = 0x20008000, 0x23408000, 0x21008000, 0x22000000
IPL_ROOM, CUST_AT, ENV_AT = 0xE000, 0x60000, 0x70000
PLACES = {'KERNEL': 0x100000, 'RAMDISK': 0x400000, 'RTOS': 0x700000, 'MISC_RTOS': 0x900000}
# the first takes 103E.08 high for a start without U-Boot, does not load MISC_RTOS and waits for the
# RTOS to be done with the flash
# the third is the RTOS alone, its loader keeps 0x22400000..0x23D00000 for itself
QUIET, FULL, ALONE = ('a2b608c1', 'a16a6e25'), ('49402df6', '598e8059'), ('63b55a21', 'f0d702cf')
ARGS = 'console=ttyS0,115200 root=/dev/ram'
# last: the vendor reads on after a 0 up to the next number
RTOS_ARGS = 'heap=1M rtosrd_addr=0x22800000 rtosrd_size=0x20000 loader=1 rtos_master=%d'
I_CACHE, SVC, MONITOR, TRAP = 0x1000, 0x1D3, 0x1D6, 0xBAD
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
f.PNI = 0xF000


def probe(out, load, tags, tag, cross):
    name = '%s/probe-%x-%x' % (out, tag, load)
    subprocess.run([cross + 'gcc', '-nostdlib', '-static', '-Wl,--build-id=none', '-Wl,-Ttext=0x%x' % load,
                    '-DTAGS=0x%x' % tags, '-DTAG=0x%x' % tag, '-DWAIT=0x4000000', '-o', name + '.elf',
                    os.path.join(ROOT, 'tools/iford_probe.S')], check=True)
    subprocess.run([cross + 'objcopy', '-O', 'binary', name + '.elf', name + '.bin'], check=True)
    return open(name + '.bin', 'rb').read()


def build(out, config):
    d = os.path.join(out, config.replace(' ', '-'))
    subprocess.run(['make', '--no-print-directory', '-C', ROOT, 'SOC=ssc029b', 'OUT=' + os.path.abspath(d),
                    'CONFIG=' + config], check=True, stdout=subprocess.DEVNULL)
    return open(d + '/ipl.bin', 'rb').read()


def flash(stock, env, files, cust=b''):
    def change(recs):
        old = named(recs, b'ENV')

        def rec(name, at, size):
            r = bytearray(old)
            r[:16] = name.ljust(16, b'\0')
            struct.pack_into('<II', r, 20, at, size)
            return r
        if cust:
            struct.pack_into('<II', named(recs, b'IPL_CUST'), 20, CUST_AT, 0x8000)
        return [r for r in recs if r is not old and bytes(r[:6]) != b'KERNEL'] + [rec(b'ENV', ENV_AT, 0x1000)] + [
            rec(n.encode(), PLACES[n], 0x200000) for n in files]
    n = bytearray(f.parts(stock, change)).ljust(0x1000000, b'\xff')
    n[ENV_AT:ENV_AT + len(env)] = env
    n[CUST_AT:CUST_AT + len(cust)] = cust
    for k, d in files.items():
        n[PLACES[k]:PLACES[k] + len(d)] = d
    return n


def with_ipl(nor, ipl):
    return bytes(ipl.ljust(IPL_ROOM, b'\xff') + nor[IPL_ROOM:])


def lines(text, same=False):
    """What each program saw; same: without what differs on purpose, the mode Linux is entered in
    (the vendor's is Monitor mode set to the normal world, with SCR left in r0), its instruction
    cache and what the second core has in its registers."""
    got = sorted([int(x, 16) for x in v.split()] for v in re.findall(r'<probe ([0-9a-f ]+)>', text))
    if same:
        for x in got:
            x[6] &= ~I_CACHE
            x[5] = MONITOR if (x[5], x[8]) == (SVC, TRAP) else x[5]
            x[8] = 1 if x[8] == TRAP else x[8]
            if x[1]:
                x[2:5] = 0, 0, 0
            if x[0] == 0x11:
                x[2] = 0
    return got


def vendor_loads_nothing(name):
    return name == 'RTOS alone'


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    p.add_argument('nor')
    p.add_argument('vendor')
    p.add_argument('--qemu', default='qemu-system-arm')
    p.add_argument('--cross', default='arm-linux-gnueabihf-')
    p.add_argument('--out', default='build/iford-systems')
    p.add_argument('-k', default='')
    p.add_argument('-v', action='store_true')
    a = p.parse_args()
    os.makedirs(a.out, exist_ok=True)
    nor = open(a.nor, 'rb').read().ljust(0x100000, b'\xff')
    read = lambda n: open(os.path.join(a.vendor, n), 'rb').read()  # noqa: E731

    linux = uimage(probe(a.out, LINUX, 0x20000000, 0x11, a.cross), 0, LINUX, LINUX)
    rtos, low = [uimage(probe(a.out, at, at - 0x8000, 0x22, a.cross), 0, at, at) for at in (RTOS, LOW)]
    files = {'KERNEL': linux, 'RTOS': rtos, 'RAMDISK': uimage(body(0x18000, 5), 0, INITRD, INITRD),
             'MISC_RTOS': body(0x20000, 9)}
    def env(master=1, args=ARGS):
        return environment([('bootdelay', '0'), ('bootargs', args), ('bootargs_rtos', RTOS_ARGS % master)])

    def pack(d, load):
        return uimage(lzma.compress(d, lzma.FORMAT_XZ, lzma.CHECK_CRC32, preset=6), 3, load, load)

    ours = {c: build(a.out, c) for c in ('FAST_BOOT=1', 'FAST_BOOT=2', 'FAST_BOOT=3', 'FAST_BOOT=3 RTOS_WAIT=1',
                                         'FAST_BOOT=3 FAST_BOOT_ESCAPE=2')}
    lone, two, wait, pin = 'FAST_BOOT=2', 'FAST_BOOT=3', 'FAST_BOOT=3 RTOS_WAIT=1', 'FAST_BOOT=3 FAST_BOOT_ESCAPE=2'
    jobs = []
    # name, vendor's loaders, build of ours, environment, files, programs that start
    for name, vendor, conf, e, change, want in (
            ('both', FULL, two, env(), {}, 2), ('RTOS first', FULL, two, env(0), {}, 1),
            ('both, flash free', QUIET, wait, env(), {'MISC_RTOS': None}, 2),
            ('RTOS first, quiet', QUIET, wait, env(0), {'MISC_RTOS': None}, 1),
            ('long command line', FULL, two, env(1, ARGS + ' x=' + 'y' * 1100), {}, 2),
            ('RTOS alone', ALONE, lone, env(), {'RTOS': low, 'MISC_RTOS': None}, 1)):
        fs = {k: v for k, v in dict(files, **change).items() if v}
        n = flash(nor, e, fs, read('cust-%s.bin' % vendor[1]))
        jobs.append((name, with_ipl(n, read('ipl-%s.bin' % vendor[0])),
                     with_ipl(flash(nor, e, fs), ours[conf]), want))
    broken = bytearray(linux)
    broken[0x80] ^= 1
    raw = [open('%s/probe-%x-%x.bin' % (a.out, t, x), 'rb').read() for t, x in ((0x11, LINUX), (0x22, RTOS))]
    for name, conf, e, change, want in (
            ('Linux alone', 'FAST_BOOT=1', env(), {}, [0x11]),
            ('packed', two, env(), {'KERNEL': pack(raw[0], LINUX), 'RTOS': pack(raw[1], RTOS)}, [0x11, 0x22]),
            ('no RAMDISK', two, env(), {'RAMDISK': None}, [0x11, 0x22]),
            ('pin', pin, env(), {}, [0x11, 0x22]),
            ('damaged kernel', 'FAST_BOOT=1', env(), {'KERNEL': bytes(broken)}, 'KERNEL has a bad CRC'),
            ('damaged kernel beside the RTOS', two, env(), {'KERNEL': bytes(broken)}, 'KERNEL has a bad CRC'),
            ('no RTOS', two, env(), {'RTOS': None}, 'RTOS is not in the partition table'),
            ('RTOS over the monitor', lone, env(), {'RTOS': uimage(raw[1], 0, 0x20000000, 0x20000000)},
             'RTOS has a bad size or address')):
        fs = {k: v for k, v in dict(files, **change).items() if v}
        jobs.append((name, None, with_ipl(flash(nor, e, fs), ours[conf]), want))
    jobs = [j for j in jobs if re.search(a.k, j[0])]

    def one(x):
        image, want = x
        if image is None:
            return ''
        until = rb'U-Boot 20[^\0]*?DRAM' if isinstance(want, str) else \
            rb'(?s)(<probe [^>]*>.*){%d}' % (len(want) if isinstance(want, list) else want)
        with tempfile.NamedTemporaryFile() as t:
            t.write(image)
            t.flush()
            return run(a.qemu, ['-M', 'ssc029b,bond=0,flash-file=%s' % t.name], None, (), until, 60)
    bad = 0
    with ThreadPoolExecutor(4) as ex:
        res = list(ex.map(one, [(i, j[3]) for j in jobs for i in j[1:3]]))
    for i, (name, vendor, _, want) in enumerate(jobs):
        v, o = res[2 * i], res[2 * i + 1]
        got = lines(o, True)
        if isinstance(want, str):
            ok = want in o and 'U-Boot 20' in o
        elif vendor is None:
            ok = [x[0] for x in got] == want and all(x[8] == (x[0] == 0x11) for x in got)
        else:
            ref = lines(v, True)
            if vendor_loads_nothing(name):
                for x in got + ref:
                    x[11:] = 0, 0
            ok = len(got) == want and got == ref
        bad += not ok
        print('%s: %s' % (name, 'FAILED' if not ok else 'ok, as the vendor' if vendor else 'ok'))
        if a.v or not ok:
            for who, t in (('vendor', v), ('ours', o)):
                print(' ', who, *[' '.join('%x' % x for x in y) for y in lines(t)], sep='\n    ')
                if not ok:
                    print(repr(t[-700:]))
    print('%d of %d failed' % (bad, len(jobs)))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

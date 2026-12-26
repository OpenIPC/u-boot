#!/usr/bin/env python3
"""ifliegen_systems.py QFN128-NOR.bin QFN88-NOR.bin VENDOR-DIR --qemu QEMU [--out DIR] [-k REGEX] [-v]

Starts a small program (ifliegen_probe.S) in place of U-Boot, Linux and an RTOS. It prints the
registers and the world it is entered in, sums of the tags and the root file system, and what
PSCI answers, and starts the second core. The vendor's chain and ours have to give the same.
"""
import argparse
import os
import re
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ifliegen_bootcheck as bc  # noqa: E402
from bootcheck import named, uimage  # noqa: E402
from infinity6c_fastboot import body, environment  # noqa: E402
from sd_qemu import run  # noqa: E402

UBOOT, LINUX, RTOS, INITRD = 0x23E00000, 0x20008000, 0x23408000, 0x21000000
KERNEL_AT, ROOTFS_AT, RTOS_AT, ENV_AT = 0x100000, 0x400000, 0x700000, 0x60000
FAST = 'ipl-965d9867.bin', 'cust-817a14d6.bin'
# the vendor's IPL_CUST leaves the instruction cache on
I_CACHE = 0x1000
# PSCI: already on, or on its way
TAKEN = 0xFFFFFFFC, 0xFFFFFFFB
ARGS = 'console=ttyS0,115200 root=/dev/ram'
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def probe(out, load, tag, cross):
    elf, raw = '%s/probe-%x-%x.elf' % (out, load, tag), '%s/probe-%x-%x.bin' % (out, load, tag)
    subprocess.run([cross + 'gcc', '-nostdlib', '-static', '-Wl,--build-id=none', '-Wl,-Ttext=0x%x' % load,
                    '-DLOAD=0x%x' % load, '-DTAG=0x%x' % tag, '-DSIZE=0x400-0x30', '-o', elf,
                    os.path.join(ROOT, 'tools/ifliegen_probe.S')], check=True)
    subprocess.run([cross + 'objcopy', '-O', 'binary', elf, raw], check=True)
    d = open(raw, 'rb').read()
    assert len(d) <= 0x400
    return d.ljust(0x400, b'\0')


def build(out, config):
    d = os.path.join(out, config.replace(' ', '-') or 'plain')
    subprocess.run(['make', '--no-print-directory', '-C', ROOT, 'SOC=ssc034a', 'OUT=' + os.path.abspath(d),
                    'CONFIG=' + config], check=True, stdout=subprocess.DEVNULL)
    return open(d + '/ipl.bin', 'rb').read()


def flash(stock, env, **files):
    def change(recs):
        old = named(recs, b'ENV')

        def rec(name, at, size):
            r = bytearray(old)
            r[:16] = name.ljust(16, b'\0')
            struct.pack_into('<II', r, 20, at, size)
            return r
        return [r for r in recs if r is not old] + [rec(b'ENV', ENV_AT, 0x1000)] + [
            rec(n.encode(), PLACES[n], 0x200000) for n in files]
    n = bytearray(bc.parts(stock, change)).ljust(0x1000000, b'\xff')
    n[ENV_AT:ENV_AT + len(env)] = env
    for k, d in files.items():
        n[PLACES[k]:PLACES[k] + len(d)] = d
    return n


PLACES = {'KERNEL': KERNEL_AT, 'rootfs': ROOTFS_AT, 'RTOS': RTOS_AT}


def with_ipl(nor, ipl, cust=b''):
    n = bytearray(nor)
    n[:bc.IPL_ROOM] = ipl.ljust(bc.IPL_ROOM, b'\xff')
    n[bc.CUST:bc.TFA_AT] = cust.ljust(bc.TFA_AT - bc.CUST, b'\xff')
    return bytes(n)


def no_tfa(nor):
    return bytes(nor[:bc.TFA_AT]) + b'\xff' * (bc.UBOOT_AT - bc.TFA_AT) + bytes(nor[bc.UBOOT_AT:])


def lines(text):
    """What each core's probe said: [name, tag, values...]."""
    out = [[w] + [int(x, 16) for x in v.split()] for w, v in re.findall(r'<(\w+) ([0-9a-f ]+)', text)]
    for x in out:
        if x[0] == 'probe':
            x[5] &= ~I_CACHE
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    p.add_argument('nor')
    p.add_argument('nor88')
    p.add_argument('vendor')
    p.add_argument('--qemu', default='qemu-system-arm')
    p.add_argument('--cross', default='arm-linux-gnueabihf-')
    p.add_argument('--out', default='build/ifliegen-systems')
    p.add_argument('-k', default='')
    p.add_argument('-v', action='store_true')
    a = p.parse_args()
    os.makedirs(a.out, exist_ok=True)
    nor = open(a.nor, 'rb').read()
    images = {t + c: build(a.out, t + c) for t in ('', 'TFA=1 ')
              for c in ('', 'FAST_BOOT=1', 'FAST_BOOT=2', 'FAST_BOOT=3')}
    fast = [open(os.path.join(a.vendor, f), 'rb').read() for f in FAST]

    img = uimage(probe(a.out, UBOOT, 0xB007, a.cross), 0, UBOOT, UBOOT)
    root = body(0x20000, 5)
    kernel = uimage(probe(a.out, LINUX, 0x11, a.cross), 0, LINUX, LINUX)
    env = environment([('bootdelay', '1'), ('bootargs', ARGS), ('bootargs_rtos', 'heap=1M loader=1')])
    env0 = environment([('bootargs', ARGS), ('bootargs_rtos', 'heap=1M rtos_master=0 loader=1')])
    rtos = probe(a.out, RTOS, 0x22, a.cross)
    linux = flash(nor, env, KERNEL=kernel, rootfs=uimage(root, 0, INITRD, INITRD))
    both = flash(nor, env, KERNEL=kernel, rootfs=uimage(root, 0, INITRD, INITRD), RTOS=rtos)
    first = flash(nor, env0, KERNEL=kernel, rootfs=uimage(root, 0, INITRD, INITRD), RTOS=rtos)
    broken = bytearray(linux)
    broken[KERNEL_AT + 0x80] ^= 1
    jobs = []
    for machine, path, bonds in (('ssc034a', a.nor, (9, 0xA, 0xD, 0xE)), ('ssc034b', a.nor88, (0, 1, 4, 5))):
        n = bytearray(open(path, 'rb').read()[:0x1000000].ljust(0x1000000, b'\xff'))
        n[bc.UBOOT_AT:bc.UBOOT_AT + len(img)] = img
        for bond in bonds:
            for t in ('', 'TFA=1 '):
                jobs.append(('%sU-Boot, package %02x' % (t, bond), '%s,bond=0x%x' % (machine, bond), bytes(n),
                             with_ipl(n if t else no_tfa(n), images[t]), [('probe', 0xB007), ('second', 0xB007)]))
    jobs += [('Linux', 'ssc034a', with_ipl(linux, *fast), with_ipl(linux, images['FAST_BOOT=1']), [('probe', 0x11), ('second', 0x11)]),
             ('damaged Linux', 'ssc034a', None, with_ipl(broken, images['FAST_BOOT=1']), ('going on to U-Boot', 'U-Boot 20')),
             ('RTOS', 'ssc034a', None, with_ipl(both, images['FAST_BOOT=2']), [('probe', 0x22), ('second', 0x22)]),
             ('Linux and RTOS', 'ssc034a', None, with_ipl(both, images['FAST_BOOT=3']), [('probe', 0x11), ('second', 0x22)]),
             ('TFA=1 Linux', 'ssc034a', None, with_ipl(linux, images['TFA=1 FAST_BOOT=1']), [('probe', 0x11), ('second', 0x11)]),
             ('TFA=1 Linux and RTOS', 'ssc034a', None, with_ipl(both, images['TFA=1 FAST_BOOT=3']), [('probe', 0x11), ('second', 0x22)]),
             ('TFA=1 Linux and RTOS, no TF-A', 'ssc034a', None, with_ipl(no_tfa(both), images['TFA=1 FAST_BOOT=3']),
              ('no TF-A to start the second core [HALT]',)),
             ('TFA=1 Linux, no TF-A', 'ssc034a', None,
              with_ipl(no_tfa(linux), images['TFA=1 FAST_BOOT=1']), ('no PSCI', '<probe 00000011 ')),
             ('RTOS first', 'ssc034a', None, with_ipl(first, images['FAST_BOOT=3']), [('probe', 0x22), ('second', 0x22)])]
    jobs = [j for j in jobs if re.search(a.k, j[0])]

    def one(x):
        machine, image, want = x
        if image is None:
            return None
        with tempfile.NamedTemporaryFile() as f:
            f.write(image)
            f.flush()
            until = rb'<second [^>]*>' if isinstance(want, list) else re.escape(want[-1].encode())
            return run(a.qemu, ['-M', '%s,flash-file=%s' % (machine, f.name)], None, (), until, 60)
    bad = 0
    with ThreadPoolExecutor(4) as ex:
        res = list(ex.map(one, [(j[1], i, j[4]) for j in jobs for i in (j[2], j[3])]))
    for i, j in enumerate(jobs):
        v, o = res[2 * i], res[2 * i + 1]
        got = lines(o)
        if isinstance(j[4], tuple):
            ok = all(x in o for x in j[4])
        else:
            ok = sorted((x[0], x[1]) for x in got) == j[4] and (v is None or lines(v) == got)
        if ok and not isinstance(j[4], tuple):
            first_core = next(x for x in got if x[0] == 'probe')
            ok = first_core[-1] in (TAKEN if j[4][0][1] != j[4][1][1] else (0,))
        bad += not ok
        print('%s: %s' % (j[0], 'ok, as the vendor' if ok and v else 'ok' if ok else 'FAILED'))
        if a.v or not ok:
            for who, t in (('vendor', v), ('ours', o)):
                if t is not None:
                    print('  %s %s' % (who, [' '.join([x[0]] + ['%x' % y for y in x[1:]]) for x in lines(t)]), '' if ok else repr(t[-500:]))
    print('%d failed' % bad)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

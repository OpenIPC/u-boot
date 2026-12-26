#!/usr/bin/env python3
"""sd_qemu.py --qemu QEMU: the SD driver of every family on its QEMU machine, without an IPL.

sd_qemu.py --qemu QEMU --machine ssc377 NOR.bin IPL.bin [IPL_SD_FIRST.bin]: cold boots with
U-Boot (the uImage at 0x20000 of NOR.bin) on a card and the flash erased after the IPL.
"""
import argparse
import os
import random
import re
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

from sd_check import build
from sd_image import fat_fs, mbr

# family: machines, the card's hosts; ssc325's detect pad follows the first host's card
MACHINES = {
    'infinity2m': (['ssd202d'], (0,)),
    'infinity3': (['msc313e'], (0,)),
    'infinity6': (['ssc325'], (0, 1)),
    'infinity6b0': (['ssc337'], (0,)),
    'infinity6e': (['ssc338q'], (0,)),
    'infinity6c': (['ssc377'], (0,)),
    'iford': (['ssc029a'], (0,)),
    'ifado': (['ssc375', 'ssc373'], (0,)),
    'ifliegen': (['ssc034a'], (0,)),
    'mercury6': (['ssc359g'], (0,)),
}
PROMPT = b'OpenIPC # '


def run(qemu, args, card, hosts, until, secs, keys=False):
    with tempfile.NamedTemporaryFile() as f:
        a = [qemu, '-display', 'none', '-monitor', 'none', '-nic', 'none', '-serial', 'stdio'] + args
        if card is not None:
            f.write(card)
            f.flush()
            for i in hosts:
                a += ['-drive', 'if=sd,index=%d,format=raw,readonly=%s,file.locking=off,file=%s' %
                      (i, 'off', f.name)]
        p = subprocess.Popen(a, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT)
        os.set_blocking(p.stdout.fileno(), False)
        out, start = b'', time.time()
        while time.time() - start < secs and not re.search(until, out):
            out += p.stdout.read() or b''
            if keys and b'autoboot' in out:
                p.stdin.write(b'\x03')
                p.stdin.flush()
            time.sleep(0.05)
        p.kill()
        p.communicate()
    return out.decode('latin1')


def rolled(data):
    s = 0
    for b in data:
        s = (s << 1 | s >> 31) + b & 0xFFFFFFFF
    return s


def card(data, scatter=None):
    fs = fat_fs(63 << 20, [('README.TXT', b'x' * 99), ('UBOOT', data)], 32, 1, scatter, 2048)
    return bytes(mbr(64 << 20, [(12, 2048, fs)]))


def drivers(a, tmp, pool):
    data = random.Random(8).randbytes(700001)
    img, bad = card(data, random.Random(1)), 0
    want = 'read 00000000 sum %08x' % rolled(data)

    def one(job):
        family, machine, there = job
        elf = os.path.join(tmp, family + '.elf')
        text = run(a.qemu, ['-M', machine, '-device', 'loader,file=%s,cpu-num=0' % elf],
                   img if there else None, MACHINES[family][1], rb'sum \w{8}', 40)
        return 'Found UBOOT, %d bytes' % len(data) in text and want in text.lower() \
            if there else 'no SD card' in text, text
    jobs = [(f, m, t) for f in MACHINES for m in MACHINES[f][0] for t in (1, 0)]
    for f in MACHINES:
        build(f, tmp, a.cross, 'start')
    for j, (ok, text) in zip(jobs, pool.map(one, jobs)):
        bad += not ok
        print('%-12s %-8s %-7s %s' % (*j[:2], 'card' if j[2] else 'no card',
                                      'ok' if ok else 'FAILED ' + repr(text[-300:])))
    return bad


def boots(a, tmp, pool):
    nor = open(a.files[0], 'rb').read().ljust(8 << 20, b'\xff')
    n = 64 + int.from_bytes(nor[0x2000C:0x20010], 'big')
    ub = nor[0x20000:0x20000 + n]
    broken = bytearray(ub)
    broken[5000] ^= 1
    at, end = (0x4000, 0x10000) if a.machine.startswith('msc') else (0, 0x9000)
    blank = b'\xff' * (len(nor) - end)
    jobs = []
    for i, f in enumerate(a.files[1:]):
        ipl = open(f, 'rb').read()
        ipl = nor[:at] + ipl.ljust(end - at, b'\xff')
        who = 'SD first' if i else 'fallback'
        for flash, there, c, reach in (
                ('erased', 'card', card(ub), 1), ('erased', 'scattered', card(ub, random.Random(3)), 1),
                ('erased', 'no card', None, 0), ('erased', 'bad file', card(bytes(broken)), 0),
                ('good', 'card', card(ub), 1), ('good', 'bad file', card(bytes(broken)), 1),
                ('good', 'no card', None, 1)):
            path = os.path.join(tmp, '%d%s%s' % (i, flash, there))
            open(path, 'wb').write(ipl + (blank if flash == 'erased' else nor[end:]))
            jobs.append((who, flash, there, c, reach, path))

    def one(job):
        until = re.escape(PROMPT) + rb'|\[HALT\]'
        return run(a.qemu, ['-M', '%s,flash-file=%s' % (a.machine, job[5])], job[3], a.index, until,
                   60, True)
    bad = 0
    for j, text in zip(jobs, pool.map(one, jobs)):
        ok = (PROMPT.decode() in text) == bool(j[4]) and ('[HALT]' in text) != bool(j[4])
        from_card = 'Found UBOOT,' in text
        bad += not ok
        print('%s, %s flash, %s: %s, %s%s' % (*j[:3], 'U-Boot prompt' if PROMPT.decode() in text else
                                             'halt' if '[HALT]' in text else 'nothing',
                                             'read the card' if from_card else 'card not read',
                                             '' if ok else ' FAILED ' + repr(text[-400:])))
    return bad


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    p.add_argument('--qemu', default='qemu-system-arm')
    p.add_argument('--machine', default='ssc377')
    p.add_argument('--index', type=int, nargs='+', default=[0], help='card hosts, ssc325: 0 1')
    p.add_argument('--cross', default='arm-linux-gnueabihf-')
    p.add_argument('files', nargs='*')
    a = p.parse_args()
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(4) as pool:
        bad = (boots if a.files else drivers)(a, tmp, pool)
    print('%d failed' % bad)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

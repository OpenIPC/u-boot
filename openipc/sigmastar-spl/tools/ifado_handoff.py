#!/usr/bin/env python3
"""tools/handoff.py for ifado: the flash tables behind the vendor's IPL stay.

ifado_handoff.py NOR.bin build/ipl.bin --qemu QEMU [--machine ssc375[,bond=0x..]] [--port N]
                 [--boot SECONDS] [--chain]

--boot runs openipl's image that long and wants U-Boot's prompt to answer a command.
--chain keeps IPL_CUST in flash, for an image built with CHAIN_CUST=1.
"""
import argparse
import hashlib
import lzma
import os
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from handoff import name, run  # noqa: E402

IPL, UBOOT = 0x8000, 0x20000
FLASH = 0x1000000
MMU_CACHE = 0x5
ASK, ANSWER = b'bdinfo', 'relocaddr'
# the last transfer's registers; 78 and 79, the FSP's own DMA, the vendor clears without a chip table
EXPECTED = {'0016.60', '0016.61', '0016.6b', '0016.78', '0016.79', '1002.06', '1002.07'}
# BDMA registers of the fill and search modes: the vendor writes zeros
ZEROED = {'1002.%02x' % n for n in range(0x0A, 0x11)}
# by the vendor IPL: its watchdog, its audio analog, the end of its memory test, without 3 MB spared
MORE = {'1d3e027b': {'0030.00', '0030.04', '0030.05', '1012.72', '1012.73', '1034.00', '1034.01',
                     '1034.03'}}


def with_ipl(stock, ipl, chain):
    if len(ipl) > IPL:
        sys.exit('the IPL has 0x8000 bytes')
    cis = int.from_bytes(stock[8:10], 'little') + 0xFFF & ~0xFFF
    cust = next(x for x in range(cis, UBOOT, 0x1000) if stock[x + 4:x + 8] in (b'IPLC', b'IPLN'))
    kept = stock[cust:UBOOT] if chain else b'\xff' * (UBOOT - cust)
    return ipl.ljust(cis, b'\xff') + stock[cis:cust] + kept + stock[UBOOT:]


def boot(qemu, machine, nor, seconds):
    """Ctrl-C all the time, so U-Boot ends at its prompt, then a command there."""
    with tempfile.TemporaryDirectory() as tmp:
        flash, serial = tmp + '/nor', tmp + '/serial'
        open(flash, 'wb').write(nor)
        with open(serial, 'wb') as out:
            q = subprocess.Popen([qemu, '-M', '%s,flash-file=%s' % (machine, flash), '-display',
                                  'none', '-serial', 'stdio', '-monitor', 'none', '-nic', 'none'],
                                 stdin=subprocess.PIPE, stdout=out, stderr=subprocess.DEVNULL)
            try:
                for i in range(seconds):
                    time.sleep(1)
                    q.stdin.write(b'\r' + ASK + b'\r' if i == seconds - 3 else b'\3')
                    q.stdin.flush()
            finally:
                q.kill()
                q.wait()
        return open(serial, 'rb').read().decode('latin1')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('nor')
    p.add_argument('ipl')
    p.add_argument('--qemu', default='qemu-system-arm')
    p.add_argument('--machine', default='ssc375')
    p.add_argument('--port', type=int, default=46320)
    p.add_argument('--boot', type=int, default=0)
    p.add_argument('--chain', action='store_true')
    p.add_argument('--out', help='only write the NOR image with openipl to this file')
    a = p.parse_args()
    stock = open(a.nor, 'rb').read()
    ours = with_ipl(stock, open(a.ipl, 'rb').read(), a.chain)
    if a.out:
        open(a.out, 'wb').write(ours)
        return
    if a.boot:
        text = boot(a.qemu, a.machine, ours, a.boot)
        print(text)
        sys.exit(not ('OpenIPC SPL' in text and 'U-Boot 20' in text and ANSWER in text))
    n = int.from_bytes(stock[UBOOT + 12:UBOOT + 16], 'big')
    uboot = lzma.decompress(stock[UBOOT + 64:UBOOT + 64 + n])
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(2) as ex:
        v, o = ex.map(lambda x: run(a.qemu, a.machine, x[0], tmp, x[1], x[2], len(uboot)),
                      [(stock, 'vendor', a.port), (ours, 'ours', a.port + 1)])
    bad = 0
    if not v[0] or v[2] != uboot or o[2] != uboot:
        print('U-Boot in DRAM: vendor %s, ours %s' % (v[2] == uboot, o[2] == uboot))
        bad += 1
    for r in sorted(set(v[0]) | set(o[0])):
        if v[0].get(r) == o[0].get(r):
            continue
        if r == 'VBAR_EL1_S':
            print('vectors: vendor in IPL_CUST (%s), ours %s' % (v[0][r], o[0][r]))
        elif r == 'SCTLR_EL1_S' and not int(o[0][r], 16) & MMU_CACHE:
            print('MMU and D-cache: vendor on (%s), ours off (%s)' % (v[0][r], o[0][r]))
        else:
            print('cpu %s: vendor %s, ours %s' % (r, v[0].get(r), o[0].get(r)))
            bad += 1
    noted = set()
    ipl = stock[:int.from_bytes(stock[8:10], 'little')]
    expected = EXPECTED | MORE.get(hashlib.md5(ipl).hexdigest()[:8], set())
    for x in sorted({x & ~3 for x in set(v[1]) | set(o[1])}):
        pv, po = ([s[1].get(x + i) for i in range(4)] for s in (v, o))
        if pv == po:
            continue
        if name(x) in expected or name(x) in ZEROED and not any(filter(None, pv + po)):
            noted.add(name(x))
            continue
        print('%s: vendor %s, ours %s' % (name(x), pv, po))
        bad += 1
    print('%s: %d CPU registers, %d peripheral registers, %d bytes of U-Boot: %d differences, '
          'expected ones in %s' % (a.machine, len(v[0]), len({x & ~3 for x in v[1]}), len(uboot),
                                   bad, ' '.join(sorted(noted)) or 'none'))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

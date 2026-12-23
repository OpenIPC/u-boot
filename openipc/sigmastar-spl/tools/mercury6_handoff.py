#!/usr/bin/env python3
"""Compare the state U-Boot is entered in on mercury6: the vendor's IPL + IPL_CUST against openipl.

mercury6_handoff.py NOR.bin build/mercury6/ipl.bin --qemu QEMU [--port N] [--bond N]

NOR.bin is OpenIPC's boot image for SSC359G. Both chains run in QEMU to U-Boot's first
instruction; CPU registers, every peripheral register written and U-Boot are compared.
"""
import argparse
import lzma
import os
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import handoff  # noqa: E402

FLASH = 16 << 20
MXP, CUST, UBOOT = 0xF000, 0x10000, 0x20000
# the flash controller after the vendor's SPI NAND probe, BDMA and progress codes
EXPECTED = ('0016.', '1002.', '1004.')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('nor')
    p.add_argument('ipl')
    p.add_argument('--qemu', default='qemu-system-arm')
    p.add_argument('--port', type=int, default=46300)
    p.add_argument('--bond', type=lambda x: int(x, 0))
    a = p.parse_args()
    stock = open(a.nor, 'rb').read()
    stock += b'\xff' * (FLASH - len(stock))
    ipl = open(a.ipl, 'rb').read()
    if stock[4:8] != b'IPL_' or stock[CUST + 4:CUST + 8] != b'IPLN' or stock.startswith(ipl):
        sys.exit('%s does not hold the vendor chain' % a.nor)
    ours = ipl + b'\xff' * (MXP - len(ipl)) + stock[MXP:CUST] + \
        b'\xff' * (UBOOT - CUST) + stock[UBOOT:]
    n = int.from_bytes(stock[UBOOT + 12:UBOOT + 16], 'big')
    uboot = lzma.decompress(stock[UBOOT + 64:UBOOT + 64 + n])
    machine = 'ssc359g' + (',bond=%#x' % a.bond if a.bond is not None else '')
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(2) as ex:
        v, o = ex.map(lambda x: handoff.run(a.qemu, machine, x[0], tmp, x[1], x[2], len(uboot)),
                      [(stock, 'vendor', a.port), (ours, 'ours', a.port + 1)])
    bad = 0
    if not v[0] or v[2] != uboot or o[2] != uboot:
        print('U-Boot in DRAM: vendor %s, ours %s' % (v[2] == uboot, o[2] == uboot))
        bad += 1
    for r in sorted(set(v[0]) | set(o[0])):
        if v[0].get(r) != o[0].get(r):
            print('cpu %s: vendor %s, ours %s' % (r, v[0].get(r), o[0].get(r)))
            bad += 1
    noted = set()
    for x in sorted({x & ~3 for x in set(v[1]) | set(o[1])}):
        pv, po = ([s[1].get(x + i) for i in range(4)] for s in (v, o))
        if pv == po:
            continue
        if handoff.name(x).startswith(EXPECTED):
            noted.add(handoff.name(x))
            continue
        print('%s: vendor %s, ours %s' % (handoff.name(x), pv, po))
        bad += 1
    print('%d CPU registers, %d peripheral registers, %d bytes of U-Boot: %d differences, '
          'expected ones in %s' % (len(v[0]), len({x & ~3 for x in v[1]}), len(uboot), bad,
                                   ' '.join(sorted(noted))))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

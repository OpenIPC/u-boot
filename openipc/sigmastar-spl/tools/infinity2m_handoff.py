#!/usr/bin/env python3
"""tools/handoff.py for infinity2m: a 0xF000 slot for the IPL, NOR or SPI NAND.

infinity2m_handoff.py FLASH.bin build/ipl.bin --qemu QEMU [--machine ssd202d] [--port N]

A NAND image is one with the spare areas, 2048+64 bytes a page: IPL in block 1, IPL_CUST in 2.
"""
import argparse
import lzma
import os
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from handoff import name, run

SCTLR_Z = 0x800
PAGE, SPARE, PAGES = 2048, 64, 64
# the last command of the flash controllers: 0016 the serial one, 1002 the DMA
EXPECTED = {'0016.%02x' % n for n in (*range(0x60, 0x70), 0x75, 0x76)} | \
           {'1002.%02x' % n for n in range(10)} | {'1004.00', '1004.02'}

# src/store/spinand.c: chip select timing, idle read mode, upper DMA address bits
NAND_STORE = {'0017.67', '0017.7d', '1002.1a', '1002.1b'}


def nor(stock, ipl):
    if len(ipl) > 0xF000:
        sys.exit('the IPL has 0xF000 bytes')
    return ipl.ljust(0xF000, b'\xff') + stock[0xF000:0x10000] + b'\xff' * 0x10000 + stock[0x20000:]


def pages(data):
    return b''.join(data[i:i + PAGE] for i in range(0, len(data), PAGE + SPARE))


def nand(stock, ipl):
    block = (PAGE + SPARE) * PAGES
    ipl = ipl.ljust(PAGE * PAGES, b'\xff')
    raw = b''.join(ipl[i:i + PAGE] + b'\xff' * SPARE for i in range(0, len(ipl), PAGE))
    return stock[:block] + raw + b'\xff' * block + stock[3 * block:]


def main():
    p = argparse.ArgumentParser()
    p.add_argument('flash')
    p.add_argument('ipl')
    p.add_argument('--qemu', default='qemu-system-arm')
    p.add_argument('--machine', default='ssd202d')
    p.add_argument('--port', type=int, default=46220)
    a = p.parse_args()
    stock = open(a.flash, 'rb').read()
    ipl = open(a.ipl, 'rb').read()
    is_nand = stock.startswith(b'MSTARSEMIUSFDCIS')
    if is_nand:
        ours, img = nand(stock, ipl), pages(stock[:8 * (PAGE + SPARE) * PAGES])[0x60000:]
    else:
        ours, img = nor(stock, ipl), stock[0x20000:]
    uboot = lzma.decompress(img[64:64 + int.from_bytes(img[12:16], 'big')])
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
        if r == 'SCTLR_EL1_S' and int(v[0][r], 16) ^ int(o[0][r], 16) == SCTLR_Z:
            continue
        print('cpu %s: vendor %s, ours %s' % (r, v[0].get(r), o[0].get(r)))
        bad += 1
    noted = set()
    for x in sorted({x & ~3 for x in set(v[1]) | set(o[1])}):
        pv, po = ([s[1].get(x + i) for i in range(4)] for s in (v, o))
        if pv == po:
            continue
        if name(x) in EXPECTED or is_nand and name(x) in NAND_STORE:
            noted.add(name(x))
            continue
        print('%s: vendor %s, ours %s' % (name(x), pv, po))
        bad += 1
    print('%s, %s: %d CPU registers, %d peripheral registers, %d bytes of U-Boot: %d differences, '
          'but for %s' % (a.machine, 'NAND' if is_nand else 'NOR', len(v[0]),
                               len({x & ~3 for x in v[1]}), len(uboot), bad,
                               ' '.join(sorted(noted))))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

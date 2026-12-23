#!/usr/bin/env python3
"""tools/handoff.py for infinity3, whose mask ROM takes the IPL from 0x4000.

infinity3_handoff.py NOR.bin build/ipl.bin --qemu QEMU [--machine msc313e] [--port N]
"""
import argparse
import lzma
import os
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from handoff import name, run

IPL, CUST, UBOOT = 0x4000, 0x10000, 0x20000
FLASH = 0x1000000
SCTLR_Z = 0x800
# the SD controller's own mode registers, which every driver sets
EXPECTED = {'1410.07', '1410.0b'}


def with_ipl(stock, ipl):
    if len(ipl) > CUST - IPL:
        sys.exit('the IPL has 0xC000 bytes')
    return stock[:IPL] + ipl.ljust(CUST - IPL, b'\0') + b'\xff' * 0xF000 + stock[0x1F000:]


def main():
    p = argparse.ArgumentParser()
    p.add_argument('nor')
    p.add_argument('ipl')
    p.add_argument('--qemu', default='qemu-system-arm')
    p.add_argument('--machine', default='msc313e')
    p.add_argument('--port', type=int, default=45921)
    p.add_argument('--out', help='only write the NOR image with openipl to this file')
    a = p.parse_args()
    stock = open(a.nor, 'rb').read().ljust(FLASH, b'\xff')
    ours = with_ipl(stock, open(a.ipl, 'rb').read())
    if a.out:
        open(a.out, 'wb').write(ours)
        return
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
        if r == 'SCTLR_EL1_S' and int(v[0][r], 16) ^ int(o[0][r], 16) == SCTLR_Z:
            print('branch prediction: only ours has it on')
        else:
            print('cpu %s: vendor %s, ours %s' % (r, v[0].get(r), o[0].get(r)))
            bad += 1
    noted = set()
    for x in sorted({x & ~3 for x in set(v[1]) | set(o[1])}):
        pv, po = ([s[1].get(x + i) for i in range(4)] for s in (v, o))
        if pv == po:
            continue
        if name(x) in EXPECTED:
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

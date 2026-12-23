#!/usr/bin/env python3
"""tools/handoff.py for infinity6e, whose vendor IPL probes an SD card before the NOR.

infinity6e_handoff.py NOR.bin build/ipl.bin --qemu QEMU [--machine ssc338q[,bond=N]]
                      [--port N] [--out FILE]
"""
import argparse
import lzma
import os
import re
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from handoff import name, run

MXP, CUST, UBOOT = 0xF000, 0x10000, 0x20000
FLASH = 0x1000000
SCTLR_Z = 0x800
# the last BDMA transfer, the mailbox, and what the probe leaves on the SD slot's pads
EXPECTED = re.compile(r'1002\.0[0-9]|1004\.0[02]|101e\.50|103c\.(1[0-7]|25|67|68)|1413\.0[7b]')


def with_ipl(stock, ipl):
    if len(ipl) > MXP:
        sys.exit('the IPL has 0xF000 bytes')
    return ipl.ljust(MXP, b'\xff') + stock[MXP:CUST] + b'\xff' * (UBOOT - CUST) + stock[UBOOT:]


def main():
    p = argparse.ArgumentParser()
    p.add_argument('nor')
    p.add_argument('ipl')
    p.add_argument('--qemu', default='qemu-system-arm')
    p.add_argument('--machine', default='ssc338q')
    p.add_argument('--port', type=int, default=46260)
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
        pv, po = ([d.get(x + i) for i in range(4)] for d in (v[1], o[1]))
        if pv == po:
            continue
        if EXPECTED.match(name(x)):
            noted.add(name(x))
            continue
        print('%s: vendor %s, ours %s' % (name(x), pv, po))
        bad += 1
    print('%d CPU registers, %d peripheral registers, %d bytes of U-Boot: %d differences, '
          'expected ones in %s' % (len(v[0]), len({x & ~3 for x in v[1]}), len(uboot), bad,
                                   ' '.join(sorted(noted))))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""tools/handoff.py for ifliegen: 0xC000 bytes for the IPL; the flash tables stay.

ifliegen_handoff.py NOR.bin build/ipl.bin --qemu QEMU [--machine ssc034a[,bond=0x..]] [--port N]
                    [--boot SECONDS] [--chain] [--no-tfa]

--boot runs openipl's image that long and wants U-Boot's prompt to answer a command.
--chain keeps IPL_CUST in flash, for an image built with CHAIN_CUST=1.
--no-tfa erases TF-A: a TFA=1 build then enters U-Boot in the secure world, the default is the same.
"""
import argparse
import lzma
import os
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from handoff import name, run  # noqa: E402
from ifado_handoff import ANSWER, boot  # noqa: E402

IPL, CUST, TFA, UBOOT = 0xC000, 0x16000, 0x1D000, 0x24000
# the last flash transfer, BDMA's fill registers, progress codes, the console's bytes
EXPECTED = {'100d.60', '100d.61', '100d.62', '100d.75', '100d.76', '1004.00',
            '1107.17'} | {'1002.%02x' % n for n in (2, *range(4, 0x11))}
# IPL_CUST's receive ring, for its serial upgrade only
EXPECTED |= {'1107.%02x' % n for n in (0, 2, 8, 9, 0xA, 0xD)}
# where the second core goes, in the vendor's TF-A and in ours
EXPECTED |= {'1020.14'}
# started for 10 s, the vendor's loaders leave it alone
WATCHDOG = {'0030.00': 1, '0030.04': 0x0E00, '0030.05': 0x0727, '0030.09': 0}
# the last command, where the vendor has written the record of a listed chip to the flash
EXPECTED |= {'100d.%02x' % n for n in (0, 1, 2, 0x78, 0x79)}


# the monitor's own: ours has one vector table and no MMU
MONITOR = {'MVBAR', 'SCR_S', 'SCTLR_EL1_S', 'VBAR_EL1_S'}


def with_ipl(stock, ipl, chain, tfa):
    if len(ipl) > IPL:
        sys.exit('the IPL has 0xC000 bytes')
    cust = stock[CUST:TFA] if chain else b'\xff' * (TFA - CUST)
    return ipl.ljust(IPL, b'\xff') + stock[IPL:CUST] + cust + \
        (stock[TFA:UBOOT] if tfa else b'\xff' * (UBOOT - TFA)) + stock[UBOOT:]


def watchdog(wrote):
    words = {}
    for x in wrote:
        if not x & 1 and wrote.get(x + 1) is not None and name(x & ~3) in WATCHDOG and not x & 2:
            words[name(x)] = wrote[x] | wrote[x + 1] << 8
    return words == WATCHDOG


def main():
    p = argparse.ArgumentParser()
    p.add_argument('nor')
    p.add_argument('ipl')
    p.add_argument('--qemu', default='qemu-system-arm')
    p.add_argument('--machine', default='ssc034a')
    p.add_argument('--port', type=int, default=46420)
    p.add_argument('--boot', type=int, default=0)
    p.add_argument('--chain', action='store_true')
    p.add_argument('--no-tfa', action='store_true')
    p.add_argument('--out', help='only write the NOR image with openipl to this file')
    a = p.parse_args()
    stock = open(a.nor, 'rb').read()
    ours = with_ipl(stock, open(a.ipl, 'rb').read(), a.chain, not a.no_tfa)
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
        if v[0].get(r) != o[0].get(r) and r not in MONITOR:
            print('cpu %s: vendor %s, ours %s' % (r, v[0].get(r), o[0].get(r)))
            bad += 1
    noted = set()
    if watchdog(o[1]) == a.chain:
        print('the watchdog is %s' % ('started' if a.chain else 'not started'))
        bad += 1
    for x in sorted({x & ~3 for x in set(v[1]) | set(o[1])}):
        pv, po = ([s[1].get(x + i) for i in range(4)] for s in (v, o))
        if name(x) in WATCHDOG and not a.chain and pv != po:
            noted.add(name(x))
            po[:2] = pv[:2]
        if pv == po:
            continue
        # the vendor writes 0 to registers of the interrupt controller that are 0 after a reset
        if x >> 12 == 0x16001 and po == [None] * 4 and pv == [0] * 4:
            noted.add(name(x))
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

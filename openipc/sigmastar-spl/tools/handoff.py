#!/usr/bin/env python3
"""Compare the state U-Boot is entered in: the vendor's IPL + IPL_CUST against openipl.

handoff.py NOR.bin build/ipl.bin --qemu QEMU [--machine ssc377]

NOR.bin is a stock OpenIPC boot image. Both chains run in QEMU to U-Boot's
first instruction; CPU registers, the last value written to every peripheral
register, and the unpacked U-Boot are compared.
"""
import argparse
import lzma
import os
import re
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

ENTRY = 0x23E00000
CPU = re.compile(r'^(cpsr|SCR_S|SCTLR_EL1_S|NSACR_S|CPACR_EL1_S|VBAR_EL1_S|MVBAR|CNTFRQ|'
                 r'CNTVOFF|HCR|ICC_\w+|ICH_\w+)\s+(0x[0-9a-f]+)', re.M)
OPS = re.compile(r'ops_write cpu \d+ mr \S+ addr 0x([0-9a-f]+) value 0x([0-9a-f]+) size (\d)')
# leftovers of the last flash transfer and progress codes
EXPECTED = {'0016.60', '0016.61', '0016.6b', '0016.75', '0016.76', '1002.02',
            '1002.07', '1004.00', '1004.02'}


def name(a):
    if a >> 24 != 0x1F:
        return '%08x' % a
    return '%04x.%02x' % ((a - 0x1F000000) >> 9, (a & 0x1FF) >> 2)


def run(qemu, machine, nor, tmp, tag, port, size):
    flash, trace, mem = (os.path.join(tmp, tag + x) for x in ('.nor', '.trc', '.mem'))
    open(flash, 'wb').write(nor)
    q = subprocess.Popen([qemu, '-M', '%s,flash-file=%s' % (machine, flash), '-S',
                          '-gdb', 'tcp:127.0.0.1:%d' % port, '-display', 'none',
                          '-serial', 'null', '-monitor', 'none', '-nic', 'none',
                          '-trace', 'memory_region_ops_write', '-D', trace],
                         stderr=subprocess.DEVNULL)
    try:
        time.sleep(1)
        out = subprocess.run(['gdb-multiarch', '-q', '-batch', '-ex', 'set architecture armv7',
                              '-ex', 'target remote 127.0.0.1:%d' % port,
                              '-ex', 'hbreak *%#x' % ENTRY, '-ex', 'c',
                              '-ex', 'info registers', '-ex', 'info registers system',
                              '-ex', 'dump binary memory %s %#x %#x' % (mem, ENTRY, ENTRY + size),
                              '-ex', 'set confirm off', '-ex', 'kill'],
                             capture_output=True, text=True, timeout=90).stdout
    finally:
        q.kill()
        q.wait()
    regs = {}
    for line in open(trace):
        m = OPS.search(line)
        if m:
            a, v = int(m[1], 16), int(m[2], 16)
            if a & ~0x1FF == 0x1F221000 or 0x1F006040 <= a < 0x1F006060:
                continue
            for i in range(int(m[3])):
                regs[a + i] = v >> 8 * i & 0xFF
    cpu = dict(CPU.findall(out))
    if 'cpsr' in cpu:
        cpu['cpsr'] = hex(int(cpu['cpsr'], 16) & 0xFFFF)
    if not os.path.exists(mem):
        sys.exit('%s: U-Boot was not reached\n%s' % (tag, out[-300:]))
    return cpu, regs, open(mem, 'rb').read()


def main():
    p = argparse.ArgumentParser()
    p.add_argument('nor')
    p.add_argument('ipl')
    p.add_argument('--qemu', default='qemu-system-arm')
    p.add_argument('--machine', default='ssc377')
    p.add_argument('--port', type=int, default=45921)
    a = p.parse_args()
    stock = open(a.nor, 'rb').read()
    ipl = open(a.ipl, 'rb').read()
    ours = ipl + b'\xff' * (0x9000 - len(ipl)) + stock[0x9000:0x10000] + \
        b'\xff' * 0x10000 + stock[0x20000:]
    n = int.from_bytes(stock[0x2000C:0x20010], 'big')
    uboot = lzma.decompress(stock[0x20040:0x20040 + n])
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(2) as ex:
        v, o = ex.map(lambda x: run(a.qemu, a.machine, x[0], tmp, x[1], x[2], len(uboot)),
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
        if name(x) in EXPECTED:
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

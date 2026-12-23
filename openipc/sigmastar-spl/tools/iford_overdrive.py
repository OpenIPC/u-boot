#!/usr/bin/env python3
"""iford_overdrive.py NOR.bin VENDOR-IPL.bin BUILD-DIR: overdrive= in the environment.

NOR.bin is for ssc029b, BUILD-DIR has a build with OVERDRIVE=1 PARTS=1. Compares the writes to the
regulators and the CPU's PLL for all values, package classes and process corners.
"""
import os
import random
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import iford_bootcheck as bc  # noqa: E402
from emu import reg  # noqa: E402

BANKS = {0x0014, 0x0015, 0x003F, 0x1032}
MARK = reg(0x003F, 0x64)
SHARED = reg(0x0014, 0x71)
SIZE = 0x1000


def env(text, head):
    d = b'bootcmd=x\0' + text + b'\0' + b'baudrate=115200\0'
    d = d.ljust(SIZE - head, b'\0')
    return struct.pack('<I', zlib.crc32(d)) + b'\1' * (head - 4) + d


def part(log):
    # another field of this register is trimmed before in openipl, after in the vendor's build
    w = [(x[1], x[2], x[3] & 0x7F) if x[2] == SHARED else x[1:] for x in log if x[0] == 'W' and (x[2] >> 9 & 0x7FFF) in BANKS]
    first = next((i for i, x in enumerate(w) if x[1] == MARK), None)
    if first is None:
        return []
    last = max(i for i, x in enumerate(w) if x[1] >> 9 & 0x7FFF == 0x1032)
    return w[first:last + 1]


def one(job):
    nor, bond, corner, regs, text, head = job
    n = bytearray(nor.ljust(0x1000000, b'\xff'))
    at = next(struct.unpack_from('<I', r, 20)[0] for r in recs(nor) if bytes(r[:4]) == b'ENV\0')
    n[at:at + SIZE] = env(text, head)
    regs = {**regs, reg(0x101F, 0x0B): corner}
    v, o = (bc.run(w, bytes(n), dict(bond=bond, regs=dict(regs))) for w in ('vendor', 'default'))
    a, b = part(v.log), part(o.log)
    ok = v.err == o.err == 'U-Boot' and a == b and v.peek(SHARED) == o.peek(SHARED)
    return ok, len(a), '%02x corner %u %s: %s/%s %u and %u writes\n  %s\n  %s' % (
        bond, corner, text, v.err, o.err, len(a), len(b), a, b)


def recs(nor):
    out = []
    bc.f.parts(nor, lambda r: out.extend(r) or r)
    return out


def main():
    nor = open(sys.argv[1], 'rb').read().ljust(0x200000, b'\xff')
    args = nor, sys.argv[3]
    r, jobs = random.Random(3), []
    for bond in (0x10, 0x30, 0x51):
        for corner in (242, 243):
            for text in (b'overdrive=0', b'overdrive=1', b'overdrive=2', b'overdrive=3', b'over=1'):
                regs = {reg(b, n): r.getrandbits(16) for b, n in
                        ((0x3F, 0x64), (0x14, 0x71), (0x14, 0x73), (0x15, 0x11), (0x15, 0x7F), (0x0E, 0x74))}
                jobs.append((nor, bond, corner, regs, text, 4))
    bad = wrote = 0
    with ProcessPoolExecutor(4, initializer=setup, initargs=args + (sys.argv[2],)) as ex:
        for ok, n, text in ex.map(one, jobs):
            bad, wrote = bad + (not ok), wrote + bool(n)
            if not ok and bad < 4:
                print(text)
    print('%u starts, %u with overdrive, %u differ' % (len(jobs), wrote, bad))
    sys.exit(bool(bad))


def setup(nor, build, vendor):
    bc.setup(nor, build)
    bc.G['vendor'] = open(vendor, 'rb').read(), None


if __name__ == '__main__':
    main()

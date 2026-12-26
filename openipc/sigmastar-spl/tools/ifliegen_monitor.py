#!/usr/bin/env python3
"""ifliegen_monitor.py VENDOR-TF-A.bin BUILD-DIR: the fuse service and the way to sleep, theirs and ours.

Every field is read and written with random fuses, locked and unlocked; then the code that
runs in the SRAM puts the DRAM to sleep. Register accesses, delays and answers are compared.
"""
import os
import random
import struct
import sys
from multiprocessing import Pool

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE  # noqa: E402
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM  # noqa: E402
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC,  # noqa: E402
                               UC_ARM_REG_R0, UC_ARM_REG_SP, UC_CPU_ARM_MAX)

from compare import symbols  # noqa: E402
from iford_builds import reg  # noqa: E402

DRAM, SRAM, OUT, BACK = 0x20000000, 0xA0000000, 0x20100000, 0x20200000
OTP, WRITE_ANY, KEY_BITS = reg(0x1018, 0), reg(0x101F, 0x0F), reg(0x1023, 0x1E)
FACTORY = 0xB9
VENDOR = 0x23FE0000
UIMAGE = 64
V_OTP, V_DELAY, V_PRINT, V_FLUSH = 0x3485, 0x19F0, 0x3C3A, 0x2A24
V_SLEEP, V_SLEEP_END, V_SLEEP_DELAY = 0x3CA2, 0x4510, 0x108
V_FIELDS, V_FACTORY, V_FACTORY_END = 0x4570, 0x4A6C, 0x4D20
BDMA_STATUS, PROGRESS = reg(0x1002, 1), reg(0x1004, 0)


def machine():
    u, log = Uc(UC_ARCH_ARM, UC_MODE_ARM, UC_CPU_ARM_MAX), []
    u.mem_map(DRAM, 0x201000)
    u.mem_map(VENDOR, 0x10000)
    u.mem_map(0x1F000000, 0x400000)
    u.mem_map(SRAM, 0x20000)
    u.hook_add(UC_HOOK_MEM_WRITE, lambda _u, _t, a, n, v, _d:
               log.append(('W', n, a, v & (1 << 8 * n) - 1)), begin=0x1F000000, end=0x1F3FFFFF)
    u.reg_write(UC_ARM_REG_CPSR, 0x1D3)
    return u, log


def skip(u, at, seen=None):
    def step(_u, _a, _n, _d):
        if seen:
            seen()
        u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR))
    u.hook_add(UC_HOOK_CODE, step, begin=at, end=at)


def fuse_call(code, base, entry, delay, delay_arg, skipped, args, fuses, any_word, key):
    u, log = machine()
    fuses = bytearray(fuses)
    u.mem_write(base, code)
    u.mem_write(OUT, b'\xa5' * 0x400)
    u.mem_write(WRITE_ANY, struct.pack('<H', any_word))
    u.mem_write(KEY_BITS, struct.pack('<H', key << 4))

    def read(_u, _t, a, _n, _v, _d):
        if a == OTP + 0xC8:
            at = struct.unpack('<H', u.mem_read(OTP + 8, 2))[0]
            u.mem_write(a, struct.pack('<H', fuses[at & 0x3FF]))

    def write(_u, _t, a, _n, v, _d):
        if a == OTP + 4 and u.mem_read(OTP, 2) == b'\x06\x95':
            at, v = (struct.unpack('<H', u.mem_read(OTP + n, 2))[0] for n in (0x0C, 0x10))
            fuses[at & 0x3FF] = v & 0xFF if FACTORY <= at else fuses[at & 0x3FF] | v & 0xFF
    u.hook_add(UC_HOOK_MEM_READ, read, begin=OTP, end=OTP + 0xFF)
    u.hook_add(UC_HOOK_MEM_WRITE, write, begin=OTP, end=OTP + 0xFF)
    skip(u, base + delay, lambda: log.append(('D', u.reg_read(UC_ARM_REG_R0 + delay_arg))))
    for s in skipped:
        skip(u, base + s)
    u.reg_write(UC_ARM_REG_SP, DRAM + 0x80000)
    u.reg_write(UC_ARM_REG_LR, BACK)
    for i, v in enumerate(args):
        u.reg_write(UC_ARM_REG_R0 + i, v)
    u.emu_start(base + entry, BACK, count=20_000_000)
    assert u.reg_read(UC_ARM_REG_PC) == BACK, 'did not come back'
    return log, bytes(u.mem_read(OUT, 0x400)), fuses


def fuse_cases(vendor):
    r = random.Random(1)
    factory = vendor[V_FACTORY:V_FACTORY_END]
    fields = {}
    for i in range(67):
        ops, fid, word, lo, hi, _w, _r = struct.unpack_from('<7H', vendor, V_FIELDS + 14 * i)
        fields[fid] = word, max(1, (hi - lo + 1) // 8)
    for op in (0, 1, 2, 3, 4):
        for fid in list(range(0x50)) + [0xA0, 0xA1, 0xFF]:
            word, size = fields.get(fid, (0, 1))
            for state in range(10 if op in (1, 2) else 1):
                at = r.choice([0, 0, size // 2 & ~3, max(size - 4, 0), size + 1, size + 300]) if op == 1 else 0
                value = r.choice([r.getrandbits(32), 0, 0xFFFFFFFF, 1 << r.randrange(8)])
                fuses = bytearray(r.randbytes(0x400) if state & 1 else 0x400)
                fuses[FACTORY:FACTORY + len(factory)] = factory
                if state in (4, 5, 6, 7):
                    fuses[0x7D:0x81] = bytes(4)
                if state in (6, 7) and at < size:
                    fuses[word + at] = r.getrandbits(8)
                if state == 8:
                    fuses[word:word + size] = r.randbytes(size)
                if state == 9 and at < size:
                    fuses[word + at:word + at + 4] = struct.pack('<I', value)
                yield (op, fid << 24 | at, value, OUT), bytes(fuses), \
                    0xA5 if state in (3, 7) else 0, r.randrange(4), size, at


def refused_early(x, y):
    """the vendor's loop looks at the bytes behind a refused or a last one too"""
    return x[1][:2] == y[1][:2] == b'\x05\xff' and x[0][:len(y[0])] == y[0]


def sleep_call(code, entry, delay, delay_unit, regs, mark):
    u, log = machine()
    u.mem_write(SRAM, code)
    u.mem_write(DRAM + 0x20, struct.pack('<QQ', *mark))
    for a, v in regs.items():
        u.mem_write(a, struct.pack('<H', v))

    def read(_u, _t, a, _n, _v, _d):
        if a == BDMA_STATUS:
            u.mem_write(a, b'\x08\0')
    u.hook_add(UC_HOOK_MEM_READ, read, begin=0x1F000000, end=0x1F3FFFFF)
    skip(u, SRAM + delay, lambda: log.append(('D', u.reg_read(UC_ARM_REG_R0) * delay_unit)))
    u.hook_add(UC_HOOK_MEM_WRITE, lambda _u, _t, _a, _n, v, _d: u.emu_stop() if v == 0xA005 else None,
               begin=PROGRESS, end=PROGRESS + 1)
    u.reg_write(UC_ARM_REG_SP, SRAM + 0x1880)
    u.emu_start(SRAM + entry, BACK, count=1_000_000)
    assert log[-1] == ('W', 2, PROGRESS, 0xA005), 'did not get to the end'
    return log, bytes(u.mem_read(DRAM, 0x40))


def fuses_differ(vendor, ours, sym):
    n = bad = burnt = events = 0
    for args, fuses, any_word, key, size, at in fuse_cases(vendor):
        x = fuse_call(vendor, VENDOR, V_OTP, V_DELAY, 1, (V_PRINT, V_FLUSH), args, fuses, any_word, key)
        y = fuse_call(ours, VENDOR, sym['otp_call'] | 1, sym['wait_us'], 0, (), args, fuses, any_word, key)
        n, events = n + 1, events + len(x[0])
        burnt += x[2] != fuses
        same = x == y or refused_early(x, y) or (args[0] == 1 and size < 4 and x[0][:len(y[0])] == y[0])
        if not same:
            bad += 1
            if bad < 6:
                at = next((i for i, (a, b) in enumerate(zip(x[0], y[0])) if a != b), min(len(x[0]), len(y[0])))
                print('fuse call', [hex(a) for a in args], hex(any_word), 'differs at', at, len(x[0]), len(y[0]),
                      x[0][at:at + 3], y[0][at:at + 3], x[1][:8].hex(), y[1][:8].hex())
    print('%d fuse calls, %d of them changed a fuse, %d events, %d differences' % (n, burnt, events, bad))
    return bad


def sleep_differs(vendor, ours, sym):
    sleeps = bad = 0
    block = ours[sym['sleep_start']:sym['sleep_end']]
    for kind in range(4):
        for trim in (0, 0x0100):
            for power in (0, 8, 0x10, 0x18):
                for fill in (0, 1, 2):
                    for mark in ((0, 0), (0x100000, 0x2000), (0xA0001000, 0x40), (0x120000000, 0x123456),
                                 (0x1000000000, 64), (0, 0x100000040)):
                        r = random.Random(fill)
                        regs = {reg(b, i): (0, 0xFFFF, r.getrandbits(16))[fill]
                                for b in (0x1010, 0x1012, 0x1020, 0x1022, 0x1038) for i in range(0x80)}
                        regs.update({reg(0x1012, 1): regs[reg(0x1012, 1)] & 0xFFFC | kind,
                                     reg(0x1E, 1): trim, reg(0x101E, 0x48): power})
                        x = sleep_call(vendor[V_SLEEP:V_SLEEP_END], 0, V_SLEEP_DELAY, 1, regs, mark)
                        y = sleep_call(block, sym['power_down'] - sym['sleep_start'] | 1,
                                       sym['delay'] - sym['sleep_start'], 1, regs, mark)
                        sleeps += 1
                        if x != y:
                            bad += 1
                            at = next((i for i, (a, b) in enumerate(zip(x[0], y[0])) if a != b), -1)
                            if bad < 6:
                                print('sleep', kind, trim, power, fill, [hex(m) for m in mark], 'differs at', at,
                                      x[0][at:at + 3], y[0][at:at + 3])
    print('%d ways to sleep, %d differences' % (sleeps, bad))
    return bad


def main():
    vendor = open(sys.argv[1], 'rb').read()
    vendor = vendor[UIMAGE:] if vendor[:4] == b'\x27\x05\x19\x56' else vendor
    ours = open(sys.argv[2] + '/secure.bin', 'rb').read()
    args = vendor, ours, symbols(sys.argv[2] + '/secure.elf')
    with Pool(2) as pool:
        parts = [pool.apply_async(f, args) for f in (fuses_differ, sleep_differs)]
        return 1 if sum(p.get() for p in parts) else 0


if __name__ == '__main__':
    sys.exit(main())

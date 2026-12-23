#!/usr/bin/env python3
"""iford_otp.py VENDOR-IPL.bin BUILD-DIR (EFUSE_SERVICE=1): the fuse service of both monitors.

Every field is read and written with the function behind the SMC vector; register writes,
delays and the answer are compared.
"""
import os
import random
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE  # noqa: E402
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM  # noqa: E402
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC,  # noqa: E402
                               UC_ARM_REG_R0, UC_ARM_REG_SP, UC_CPU_ARM_MAX)

from compare import symbols  # noqa: E402
from ifado_otp import BACK, BASE, OUT, joined  # noqa: E402
from iford_builds import reg  # noqa: E402

OTP, KEY_BITS = reg(0x1018, 0), reg(0x101F, 0x70)
MONITOR_HEAD = bytes.fromhex('0040a0e10150a0e1')
CALL, DELAY = 0x92C, 0xABC


def call(code, entry, delay, unit, args, fuses, big):
    u, log = Uc(UC_ARCH_ARM, UC_MODE_ARM, UC_CPU_ARM_MAX), []
    u.mem_map(0x20000000, 0x1000000)
    u.mem_map(0x1F000000, 0x400000)
    u.mem_write(BASE, code)
    u.mem_write(OUT, b'\xa5' * 0x800)
    u.mem_write(KEY_BITS, struct.pack('<H', big << 15))

    def write(_u, _t, a, size, v, _d):
        log.append(('W', size, a, v & (1 << 8 * size) - 1))

    def read(_u, _t, a, size, _v, _d):
        if a in (OTP + 0xC8, OTP + 0xCC):
            at = struct.unpack('<H', u.mem_read(OTP + 8, 2))[0]
            v = struct.unpack_from('<I', fuses, (at & 0x3FF) * 4)[0]
            u.mem_write(a, struct.pack('<H', v >> 16 if a == OTP + 0xCC else v & 0xFFFF))

    def step(_u, _a, _s, _d):
        log.append(('D', u.reg_read(UC_ARM_REG_R0) * unit))
        u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR))
    u.hook_add(UC_HOOK_MEM_WRITE, write, begin=0x1F000000, end=0x1F3FFFFF)
    u.hook_add(UC_HOOK_MEM_READ, read, begin=0x1F000000, end=0x1F3FFFFF)
    u.hook_add(UC_HOOK_CODE, step, begin=delay, end=delay)
    u.reg_write(UC_ARM_REG_CPSR, 0x1D3)
    u.reg_write(UC_ARM_REG_SP, 0x20001600)
    u.reg_write(UC_ARM_REG_LR, BACK)
    for i, v in enumerate(args):
        u.reg_write(UC_ARM_REG_R0 + i, v)
    u.emu_start(entry, BACK, count=3_000_000)
    return log, bytes(u.mem_read(OUT, 0x800)), u.reg_read(UC_ARM_REG_PC)


def main():
    vendor = open(sys.argv[1], 'rb').read()
    at = vendor.index(MONITOR_HEAD)
    vendor = vendor[at:at + 0xDE0]
    sym = symbols(sys.argv[2] + '/ipl.elf')
    raw = open(sys.argv[2] + '/ipl.bin', 'rb').read()
    at = sym['__monitor_load'] - 0xA0000000
    ours = raw[at:at + sym['__monitor_end'] - sym['__monitor_start']]
    r = random.Random(1)
    n = bad = events = answers = 0
    for op in (0, 1, 2, 3):
        for field in list(range(0x44)) + list(range(0x9E, 0xAB)) + [0xFF]:
            for off in (0, 1, 7, 300) if op == 1 else (0,):
                for v in (0, r.getrandbits(32)) if op == 1 else (0, 1, 2):
                    fuses = bytearray(r.randbytes(0x1000))
                    fuses[0x43] = 1 if v == 2 else 0
                    a = (OUT, op, field << 24 | off, v)
                    big = v == 1
                    x = call(vendor, BASE + CALL, BASE + DELAY, 1, a, fuses, big)
                    y = call(ours, sym['otp_call'] | 1, sym['wait_us'], 6, a, fuses, big)
                    n, events = n + 1, events + len(x[0])
                    answers += x[1][:2] == b'\0\0'
                    if (joined(x[0]), x[1:]) != (joined(y[0]), y[1:]):
                        bad += 1
                        if bad < 6:
                            print('op %d field %02x+%d value %x: %s | %s' % (
                                op, field, off, v, x[0][:3] + [x[1][:12].hex()],
                                y[0][:3] + [y[1][:12].hex()]))
    print('fuse service: %u calls (%u served), %u events, %u differ' % (n, answers, events, bad))
    sys.exit(bool(bad) or not answers)


if __name__ == '__main__':
    main()

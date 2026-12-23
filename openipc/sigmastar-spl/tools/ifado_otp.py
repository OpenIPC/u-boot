#!/usr/bin/env python3
"""ifado_otp.py VENDOR-IPL.bin BUILD-DIR/everything: the fuse service of both monitors.

Every field is read and written with the function behind the SMC vector; register writes,
delays and the answer are compared.
"""
import random
import struct
import sys

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, Uc, UC_ARCH_ARM, UC_MODE_ARM
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                               UC_ARM_REG_SP, UC_CPU_ARM_MAX)

from compare import symbols

BASE, OUT, BACK = 0x20000400, 0x20800000, 0x20900000
OTP = 0x1F004200
VENDOR = slice(0x5EFC, 0x679C)
VENDOR_CALL, VENDOR_DELAY = 0x20000868, 0x20000A80


def call(code, entry, delay, unit, args, fuses):
    u, log = Uc(UC_ARCH_ARM, UC_MODE_ARM, UC_CPU_ARM_MAX), []
    u.mem_map(0x20000000, 0x1000000)
    u.mem_map(0x1F000000, 0x400000)
    u.mem_write(BASE, code)
    u.mem_write(OUT, b'\xa5' * 0x800)

    def write(_u, _t, a, size, v, _d):
        log.append(('W', size, a, v & (1 << 8 * size) - 1))

    def read(_u, _t, a, size, _v, _d):
        if a == OTP + 0xC8:
            at = struct.unpack('<H', u.mem_read(OTP + 8, 2))[0]
            u.mem_write(a, bytes([fuses[at & 0xFFF], 0]))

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


def joined(log):
    """Delays in a row are one."""
    out = []
    for x in log:
        if x[0] == 'D' and out and out[-1][0] == 'D':
            out[-1] = ('D', out[-1][1] + x[1])
        else:
            out.append(x)
    return out


def main():
    vendor = open(sys.argv[1], 'rb').read()[VENDOR]
    sym = symbols(sys.argv[2] + '/ipl.elf')
    raw = open(sys.argv[2] + '/ipl.bin', 'rb').read()
    at = sym['__monitor_load'] - 0xA0000000
    ours = raw[at:at + sym['__monitor_end'] - sym['__monitor_start']]
    r = random.Random(1)
    fuses = r.randbytes(0x1000)
    n = bad = events = 0
    for op in (0, 1, 2, 3):
        for field in range(0x30):
            for off in (0, 1, 9) if op == 1 else (0,):
                for v in (0, 1, 0x55, 0x1234, r.getrandbits(32)) if op == 1 else (0,):
                    a = (OUT, op, field << 24 | off, v)
                    x = call(vendor, VENDOR_CALL, VENDOR_DELAY, 1, a, fuses)
                    y = call(ours, sym['otp_call'] | 1, sym['wait_us'], 6, a, fuses)
                    n, events = n + 1, events + len(x[0])
                    if (joined(x[0]), x[1:]) != (joined(y[0]), y[1:]):
                        bad += 1
                        if bad < 6:
                            print('op %d field %02x+%d value %x: %s | %s' % (
                                op, field, off, v, x[0][:3] + [x[1][:12].hex()],
                                y[0][:3] + [y[1][:12].hex()]))
    print('fuse service: %u calls, %u events, %u differ' % (n, events, bad))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""infinity2m_crypt.py VENDOR-DIR BUILD-DIR: RSA/SHA and AES register writes, vendor's and ours.

VENDOR-DIR has the signing IPL_CUSTs (cust-4262a413, cust-c69b0983), BUILD-DIR an image built
with CONFIG="AUTH=1 DECRYPT=2". Only the engine's writes are compared, not what it computes.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from unicorn.arm_const import (UC_ARM_REG_C1_C0_2, UC_ARM_REG_CPSR, UC_ARM_REG_FPEXC,
                               UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                               UC_ARM_REG_SP)

from compare import symbols
from emu import IMI, Soc, reg

CUST, UIMAGE = 0x23C00000, 0x23D00000
DATA, LEN, KEY = UIMAGE + 0x40, 0x1230, 0x23D08000
TRAILER = 0x110
RAM_OUT_UNUSED = 0xC8       # the vendor reads the whole RSA result, ours the hash


class Engine(Soc):
    READY = {reg(0x1122, 0x0F): 1, reg(0x1122, 0x7F): 1, reg(0x1122, 0x29): 2}

    def on_read(self, a, size):
        if a in self.READY:
            self.poke(a, self.READY[a])


def writes(image, base, fn, args, mem=()):
    s = Engine(image, base=base)
    s.u.mem_write(DATA, bytes(range(256)) * 0x60)
    for a, d in mem:
        s.u.mem_write(a, d)
    for r, v in ((UC_ARM_REG_CPSR, 0x1D3), (UC_ARM_REG_C1_C0_2, 0xF00000),
                 (UC_ARM_REG_FPEXC, 0x40000000), (UC_ARM_REG_LR, IMI + 0x3F001),
                 (UC_ARM_REG_SP, 0x23F00000 if base == CUST else IMI + 0xF000),
                 *zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2), args)):
        s.u.reg_write(r, v)
    s.u.emu_start(fn | 1, IMI + 0x3F000, count=2000000)
    out, skip = [], False
    for kind, _, a, v in s.log:
        n = (a - reg(0x1122, 0)) // 4
        if kind != 'W' or not 0 <= n < 0x80:
            continue
        if n == 0x22 and v >= RAM_OUT_UNUSED:
            skip = True
        elif skip:
            skip = False
        else:
            out.append((n, v))
    return out


def main():
    vendor, build = sys.argv[1:3]
    sdk, xm = (open('%s/cust-%s.bin' % (vendor, n), 'rb').read() for n in ('4262a413', 'c69b0983'))
    ours = open(build + '/ipl.bin', 'rb').read()
    check = symbols(build + '/ipl.elf')['auth_uimage']
    trailer = struct.unpack_from('<H', ours, 8)[0] - TRAILER
    rsa, aes = bytes(range(1, 256)) + b'\1', bytes(range(17, 33))

    def mine(bond, mark, keys=b''):
        im = bytearray(ours)
        im[trailer:trailer + TRAILER] = keys.ljust(TRAILER, b'\0')
        hdr = bytes.fromhex('27051956') + bytes(59) + mark
        return writes(bytes(im), IMI, check, (UIMAGE, 0x40 + LEN, IMI + trailer),
                      [(reg(0x101E, 0x48), bytes([bond, 0])), (UIMAGE, hdr)])

    def theirs(im, fn, key=b''):
        return writes(im, CUST, fn, (DATA, LEN, KEY if key else 0), [(KEY, key)] if key else ())

    sdk_aes, sdk_sig, xm_aes = 0x23C00A4A, 0x23C00A82, 0x23C00A26
    bad = 0
    for what, v, o in (
            ('SDK, marked', theirs(sdk, sdk_aes), mine(0x1E, b'E')),
            ('XM, marked', theirs(xm, xm_aes), mine(0x1B, b'E')),
            ('SDK, signed, keys in the fuses', theirs(sdk, sdk_sig) + theirs(sdk, sdk_aes),
             mine(0x1E, b'x')),
            ('SDK, signed, own keys', theirs(sdk, sdk_sig, rsa) + theirs(sdk, sdk_aes, aes),
             mine(0x1E, b'x', rsa + aes))):
        at = next((i for i, (a, b) in enumerate(zip(v, o)) if a != b), min(len(v), len(o)))
        bad += v != o
        print('%s: %d writes, %s' % (what, len(v), 'the same' if v == o else 'differ at %d: %s / %s' %
                                     (at, v[at:at + 4], o[at:at + 4])))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

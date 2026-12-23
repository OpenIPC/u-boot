#!/usr/bin/env python3
"""infinity6_crypt.py VENDOR-DIR BUILD6B0 BUILD6 KEYHASH: signature checks, the vendor's and ours.

The first two builds are made with AUTH=1, the third with AUTH=1 AUTH_KEY_HASH=1 CHAIN_CUST=1
(all three with unstripped ipl.elf). Compared: register writes of the signature check, and with
a working SHA-256 behind the registers the digest and which keys pass for the hash in the fuses.
"""
import hashlib
import os
import random
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from unicorn.arm_const import (UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC,
                               UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                               UC_ARM_REG_SP)

from compare import symbols
from emu import IMI, reg
from profiles.infinity6b0 import Soc

DATA, KEY, OUT, LEN = 0x23C00000, 0x23D08000, 0x23D10000, 0x1230
RAM_OUT_UNUSED = 0xC8       # the vendor reads the whole RSA result, ours the hash


def aes(n):
    return reg(0x1122, n)


class Engine(Soc):
    high = bytes(16)

    def on_read(self, a, size):
        if a in (aes(0x0F), aes(0x29)):
            self.poke(a, 1 if a == aes(0x0F) else 2)

    def on_write(self, a, size, v):
        if a == aes(8) and v & 1:
            at, n = (self.peek(aes(r)) | self.peek(aes(r + 1)) << 16 for r in (0x0A, 0x0C))
            d = hashlib.sha256(bytes(self.u.mem_read(at + 0x20000000, n))).digest()
            for i in range(16):
                self.after(aes(0x10 + i), struct.unpack_from('<H', d, 2 * i)[0])
        if a == reg(0x20, 0x29):
            w = self.high[v & 0xC:(v & 0xC) + 4]
            for i in (0, 1):
                self.after(reg(0x20, 0x2E + i), struct.unpack_from('<H', w, 2 * i)[0])


def call(image, fn, args, mem=(), **kw):
    s = Engine(image)
    for k, v in kw.items():
        setattr(s, k, v)
    s.u.mem_write(DATA, bytes(range(256)) * 0x60)
    for a, d in mem:
        s.u.mem_write(a, bytes(d))
    for r, v in ((UC_ARM_REG_C1_C0_2, 0xF00000), (UC_ARM_REG_FPEXC, 0x40000000),
                 (UC_ARM_REG_LR, IMI + 0x3F001),
                 *zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2), args)):
        s.u.reg_write(r, v)
    s.stop_at = IMI + 0x3F000
    s.u.mem_write(IMI + 0x3F000, b'\x00\xbf' * 4)
    s.run(IMI + 0x18000, fn | 1)
    if s.err != 'stop':
        sys.exit('%x: %s' % (fn, s.err))
    return s


def writes(s):
    out, skip = [], False
    for kind, _, a, v in s.log:
        n = (a - aes(0)) // 4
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
    vendor, *builds = sys.argv[1:]
    read = lambda n: open('%s/%s.bin' % (vendor, n), 'rb').read()
    ours = [(open(b + '/ipl.bin', 'rb').read(), symbols(b + '/ipl.elf')) for b in builds]
    b05, b24, sdk = (read(n) for n in ('infinity6b0/ipl-a8f6edb2', 'infinity6b0/ipl-68473b69',
                                       'infinity6/ipl-dd5ffd05'))
    key = bytes(range(1, 256)) + b'\1'
    zero = IMI + 0x3E000
    bad = 0

    def same(what, v, o):
        nonlocal bad
        at = next((i for i, (a, b) in enumerate(zip(v, o)) if a != b), min(len(v), len(o)))
        bad += v != o or not v
        print('%s: %d writes, %s' % (what, len(v), 'the same' if v == o else 'differ at %d: %s / %s' %
                                     (at, v[at:at + 4], o[at:at + 4])))

    def mine(i, k):
        im, sym = ours[i]
        return writes(call(im, sym['auth_check'], (DATA, LEN, k), [(KEY, key), (zero, bytes(4))]))

    same('infinity6b0 g05c44be, key in the fuses', writes(call(b05, 0xA00001E8, (DATA, LEN, 0))),
         mine(0, zero))
    same('infinity6b0 g24c6467, key in the image',
         writes(call(b24, 0xA00001E6, (DATA, LEN, KEY), [(KEY, key)])), mine(0, KEY))
    same('infinity6 g46f4be6, key in the fuses', writes(call(sdk, 0xA0000B7C, (LEN,))), mine(1, zero))

    d = hashlib.sha256(key).digest()
    s = call(b24, 0xA0000EC0, (KEY, 0x100, OUT), [(KEY, key)])
    ok = bytes(s.u.mem_read(OUT, 32)) == d
    bad += not ok
    print('g24c6467 leaves the digest', 'in order' if ok else 'in another order')
    im, sym = ours[2]
    r, wrong = random.Random(1), 0
    for i in range(80):
        fused, partial = bytearray(d[::-1]), i & 1
        hit = r.randrange(32) if i >= 4 else None
        if hit is not None:
            fused[hit] ^= 1 << r.randrange(8)
        regs = [(reg(0x20, 0x16 + n), fused[2 * n:2 * n + 2]) for n in range(8)]
        regs += [(KEY, key), (reg(0x20, 4), bytes([0x80 * partial, 0]))]
        s = call(im, sym['auth_key_fused'], (KEY,), regs, high=bytes(fused[16:]))
        passed = s.u.reg_read(UC_ARM_REG_R0) == 0
        wrong += passed != (hit is None or bool(partial) and hit >> 2 == 1)
    print('key hash in the fuses: 80 cases, %d wrong' % wrong)
    sys.exit(bool(bad + wrong))


if __name__ == '__main__':
    main()

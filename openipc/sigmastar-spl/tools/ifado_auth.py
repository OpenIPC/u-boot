#!/usr/bin/env python3
"""ifado_auth.py VENDOR-NOR.bin BUILD-DIR [-k TEXT] [-v]: signed boot, vendor against openipl.

The SHA, RSA and AES engines are modelled to work for real; keys are made with openssl.
BUILD-DIR has everything/ and nochain/ as `make everything nochain` leaves them.
"""
import argparse
import hashlib
import random
import re
import struct
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

import ifado_bootcheck as bc
from bootcheck import crc16, uimage
from emu import DRAM, IMI, reg

CUST, UBOOT = 0x10000, 0x20000
IMAGE_AT = 0x100000
FUSED_AES = {n: hashlib.sha256(b'%d' % n).digest() for n in range(16)}
MODES = {0: 'ecb', 1: 'ctr', 2: 'cbc'}
FLAG = {'ecb': 1, 'ctr': 3, 'cbc': 5}
KEYS = {}


def eng(n):
    return reg(0x1122, n)


def openssl(args, data=b''):
    return subprocess.run(['openssl', *args], input=data, capture_output=True, check=True).stdout


def new_key(bits):
    text = openssl(['rsa', '-noout', '-text'], openssl(['genrsa', str(bits)])).decode()

    def number(name):
        m = re.search(name + r':\s*\n((?:\s+[0-9a-f:]+\n)+)', text)
        return int(re.sub(r'[\s:]', '', m[1]), 16)
    return number('modulus'), number('privateExponent')


def aes(mode, key, iv, data, encrypt):
    args = ['enc', '-e' if encrypt else '-d', '-aes-%d-%s' % (8 * len(key), mode), '-nopad',
            '-K', key.hex()]
    return openssl(args + (['-iv', iv.hex()] if mode != 'ecb' else []), data)


def fuse_key(n):
    return FUSED_AES[n][:32 if n > 8 else 16]


class Engines(bc.FlashBoard):
    """1122.xx: digests, signatures and decryption done when their start bits are written."""

    def __init__(self, *a, fused_rsa=0, **kw):
        self.ram, self.at, self.loaded = {}, 0, False
        self.fused_rsa, self.used = fused_rsa, []
        super().__init__(*a, **kw)
        # the vendor stores each digest at address 0 too, the mask ROM
        self.u.mem_map(0, 0x1000)

    def pair(self, n):
        return self.peek(eng(n)) | self.peek(eng(n + 1)) << 16

    def where(self, n, side):
        return self.pair(n) + (IMI if self.peek(eng(0x5D)) & side else DRAM)

    def number(self, slot, words):
        return sum(self.ram.get(slot + i, 0) << 32 * i for i in range(words))

    def rsa(self):
        ctrl = self.peek(eng(0x28))
        words = (ctrl >> 8 & 0x7F) + 1
        n = self.fused_rsa if ctrl & 2 else self.number(0x100, words)
        e = 65537 if ctrl & 2 else self.number(0, 1)
        out = pow(self.number(0x200, words) % n, e, n) if n else 0
        for i in range(words):
            self.ram[0x300 + i] = out >> 32 * i & 0xFFFFFFFF
        self.used.append('rsa%d%s' % (32 * words, ' fuse' if ctrl & 2 else ''))

    def sha(self):
        n = self.pair(0x0C)
        at = self.where(0x0A, 0x40)
        d = hashlib.sha256(self.u.mem_read(at, n)).digest()
        for i in range(16):
            self.poke(eng(0x10 + i), int.from_bytes(d[30 - 2 * i:32 - 2 * i], 'big'))
        self.poke(eng(0x0F), 1)

    def aes(self):
        mode, sel = self.peek(eng(0x51)), self.peek(eng(0x79))
        bits = 32 if self.peek(eng(0x77)) & 0x3000 else 16
        key = ((sel & 0x4E0) + 0x220) >> 6 if bits == 32 else 8 if sel & 0x400 else sel >> 5 & 7
        iv = b''.join(self.peek(eng(0x6F - i)).to_bytes(2, 'big') for i in range(8))
        name, n = MODES[mode >> 12 & 3], self.pair(0x54)
        src = bytes(self.u.mem_read(self.where(0x52, 0x20), n))
        out = aes(name, FUSED_AES[key][:bits], iv, src, False)
        self.u.mem_write(self.where(0x56, 0x20), out)
        self.poke(eng(0x7F), 1)
        self.used.append('aes%d-%s slot %d' % (8 * bits, name, key))

    def rd(self, u, t, a, size, v, d):
        if a in (eng(0x25), eng(0x26)):
            w = self.ram.get(self.at, 0)
            self.poke(a, w >> 16 if a == eng(0x26) else w & 0xFFFF)
        super().rd(u, t, a, size, v, d)

    def wr(self, u, t, a, size, v, d):
        super().wr(u, t, a, size, v, d)
        v &= (1 << 8 * size) - 1
        if a == eng(0x22):
            # 128 words fit in each of the four places, though their numbers are 64 apart
            self.at = min(v >> 6, 3) << 8 | v - (min(v >> 6, 3) << 6)
            self.loaded |= v == 0x80
        elif a == eng(0x23):
            self.low = v
        elif a == eng(0x24):
            self.ram[self.at] = v << 16 | self.low
            self.at += 1
        elif a == eng(0x27) and v & 1 and self.loaded:
            self.loaded = False
            self.rsa()
            self.poke(eng(0x29), 2)
        elif a == eng(0x28) and v & 1:
            self.poke(eng(0x29), 0)
        elif a == eng(0x08) and v & 1 and not self.peek(a) & 1:
            self.sha()
        elif a == eng(0x50) and v & 1 and not self.peek(a) & 1:
            self.aes()


def mgf(seed, n):
    return b''.join(hashlib.sha256(seed + struct.pack('>I', i)).digest()
                    for i in range(n // 32 + 1))[:n]


def sign(data, key, pss, salt=b''):
    n, d = key
    k, h = n.bit_length() // 8, hashlib.sha256(data).digest()
    if pss:
        h = hashlib.sha256(bytes(8) + h + salt).digest()
        db = bytes(k - 34 - len(salt)) + b'\1' + salt
        db = bytes(a ^ b for a, b in zip(db, mgf(h, len(db))))
        m = bytes([db[0] & 0x7F]) + db[1:] + h + b'\xbc'
    else:
        m = b'\0\1' + b'\xff' * (k - 35) + b'\0' + h
    return pow(int.from_bytes(m, 'big'), d, n).to_bytes(k, 'big')


def with_key(image, public, tail):
    """The image with another key where its check looks: at the end, in an IPL before 16 bytes."""
    b = bytearray(image + bytes(-len(image) % 16) + public + bytes(tail))
    struct.pack_into('<H', b, 8, len(b))
    struct.pack_into('<H', b, 12, crc16(b[16:]))
    return bytes(b)


def sbot(inner, key, pss, salt, crypt=None):
    inner += bytes(-len(inner) % 16)
    tail = b''
    if crypt:
        mode, select, slot, iv = crypt
        inner = inner[:64] + aes(mode, fuse_key(slot), iv, inner[64:], True)
        tail = b'SSTARSBT' + bytes(2) + bytes([select, FLAG[mode]]) + bytes(4) + iv
    body = inner + tail + sign(inner + tail, key, pss, salt)
    if not tail:
        body += bytes(32)
    h = bytearray(uimage(body, 0, bc.UBOOT, bc.UBOOT))
    h[32:64] = b'sbot'.ljust(32, b'\0')
    h[4:8] = bytes(4)
    h[4:8] = struct.pack('>I', bc.zlib.crc32(h[:64]))
    return bytes(h)


def run(which, case):
    nor, bits, pss, crypt, fused, hurt = case
    r = random.Random(repr((bits, pss, fused)))
    key = KEYS[bits]
    public = bytes(bits // 8) if fused else key[0].to_bytes(bits // 8, 'big')
    image, sym = bc.G[which]
    # openipl built with AUTH=1 ends in room for a 2048-bit key
    image = with_key(image[:-0x110] if sym else image, public, 16)
    cust = with_key(nor[CUST:CUST + struct.unpack_from('<H', nor, CUST + 8)[0]], public, 0)
    cust += sign(cust, key, pss, r.randbytes(pss))
    n = struct.unpack_from('>I', nor, UBOOT + 12)[0]
    ub = sbot(bytes(nor[UBOOT:UBOOT + 64 + n]), key, pss, r.randbytes(pss), crypt)

    def move(recs):
        for name, at, size in ((b'IPL_CUST', CUST, 0x8000), (b'UBOOT', IMAGE_AT, 0x80000)):
            struct.pack_into('<II', bc.named(recs, name), 20, at, size)
        return [x for i, x in enumerate(recs) if bytes(x[:6]) != b'UBOOT\0' or x is
                bc.named(recs, b'UBOOT')]
    flash = bc.parts(nor, move)
    flash[CUST:CUST + len(cust)] = cust
    flash[IMAGE_AT:IMAGE_AT + len(ub)] = ub
    if hurt:
        at = {'cust': CUST + 0x400, 'uboot': IMAGE_AT + 0x4000,
              'signature': IMAGE_AT + len(ub) - 0x80}[hurt]
        flash[at] ^= 1
    if hurt == 'cust' and which == 'nochain':
        flash[IMAGE_AT + 0x4000] ^= 1
    b = Engines(image, bc.Flash(flash, bc.W25Q128), strap=0x11, bond=0x15, dram_mb=128,
                corner=0xC000 if bits == 4096 else 0, fused_rsa=key[0],
                delay=sym['delay_ticks'] if sym else bc.VENDOR_DELAY)
    b.boot(IMI if sym else IMI + 0x20, limit=150_000_000)
    if b.err == 'U-Boot' and bytes(b.u.mem_read(bc.UBOOT, len(bc.G['uboot']))) != bc.G['uboot']:
        b.err = 'another U-Boot'
    return b


def check(job):
    name, which, case = job
    want = 'halt' if case[-1] else 'U-Boot'
    v, o, bad = run('vendor', case), run(which, case), []
    # the vendor's loop over a 479-byte PSS mask has an 8-bit counter and never ends,
    # in IPL_CUST too
    endless = case[1] == 4096 and case[2]
    ends = [x.err.split(',')[0] for x in (v, o)]
    if endless:
        good = ends[0] == 'count' and (ends[1] == want if which == 'nochain' else
                                       ends[1] in ('count', 'halt'))
    else:
        good = ends == [want, want]
    if not good:
        bad.append('ended %s / %s, not %s' % (v.err, o.err, want))
    if not case[-1] and not endless and set(v.used) != set(o.used):
        bad.append('engines %s / %s' % (v.used, o.used))
    return name, which, bad, o.used, (v.uart + b'\n-- ours --\n' + o.uart).decode('latin1')


def setup(nor, build, keys):
    bc.setup(nor, build)
    KEYS.update(keys)


def main():
    a = argparse.ArgumentParser()
    a.add_argument('nor')
    a.add_argument('build')
    a.add_argument('-v', action='store_true')
    a.add_argument('-k', default='')
    a = a.parse_args()
    nor = open(a.nor, 'rb').read().ljust(0x1000000, b'\xff')
    keys = {bits: new_key(bits) for bits in (2048, 4096)}
    iv, cases = bytes(range(16, 32)), []
    for bits in (2048, 4096):
        for pss in (0, 32, 20):
            for fused in (0, 1):
                cases.append(('%d %s%s' % (bits, 'pss %d' % pss if pss else 'raw',
                                           ' fuse' if fused else ''),
                              (nor, bits, pss, None, fused, None)))
        for hurt in ('cust', 'uboot', 'signature'):
            for pss in (0, 32):
                cases.append(('%d %s damaged %s' % (bits, 'pss' if pss else 'raw', hurt),
                              (nor, bits, pss, None, 0, hurt)))
    for mode, select, slot in (('ecb', 4, 9), ('ctr', 8, 1), ('cbc', 8, 1), ('cbc', 1, 10),
                               ('cbc', 15, 8), ('ctr', 7, 12), ('cbc', 14, 7), ('cbc', 20, 9)):
        cases.append(('%s select %d' % (mode, select),
                      (nor, 2048, 0, (mode, select, slot, iv), 0, None)))
    jobs = [(n, w, c) for i, (n, c) in enumerate(cases) for w in ('everything', 'nochain')
            if a.k in n]
    bad = 0
    with ProcessPoolExecutor(bc.JOBS, initializer=setup, initargs=(nor, a.build, keys)) as ex:
        for name, which, why, used, uart in ex.map(check, jobs):
            bad += bool(why)
            if why or a.v:
                print('%s (%s): %s %s' % (name, which, ', '.join(why) or 'ok', used), flush=True)
            if a.v:
                print(uart)
    print('%u signed boots, %u differ' % (len(jobs), bad))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

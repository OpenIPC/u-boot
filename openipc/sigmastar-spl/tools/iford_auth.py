#!/usr/bin/env python3
"""tools/ifado_auth.py for iford.

iford_auth.py VENDOR-NOR.bin BUILD-DIR [-k TEXT] [-v]
"""
import argparse
import os
import random
import struct
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ifado_auth as base  # noqa: E402
import ifliegen_auth as signed  # noqa: E402
import iford_bootcheck as bc  # noqa: E402
from emu import IMI, reg  # noqa: E402
from iford_builds import DELAY_HEAD, steps  # noqa: E402
from profiles import iford as p  # noqa: E402

CUST, IMAGE_AT = 0x18000, 0x100000
eng = base.eng


class Engines(p.Soc):
    """The RSA memory has 128 words each for signature, exponent, key and result."""
    pair, where, number = base.Engines.pair, base.Engines.where, base.Engines.number
    rsa, sha, aes = base.Engines.rsa, base.Engines.sha, base.Engines.aes

    def __init__(self, *a, fused_rsa=0, **kw):
        self.ram, self.at, self.loaded = {}, 0, False
        self.fused_rsa, self.used = fused_rsa, []
        super().__init__(*a, **kw)

    def rd(self, u, t, a, size, v, d):
        if a in (eng(0x25), eng(0x26)):
            w = self.ram.get(self.at, 0)
            self.poke(a, w >> 16 if a == eng(0x26) else w & 0xFFFF)
        super().rd(u, t, a, size, v, d)

    def wr(self, u, t, a, size, v, d):
        super().wr(u, t, a, size, v, d)
        v &= (1 << 8 * size) - 1
        if a == eng(0x22):
            self.at = (2, 0, 1, 3)[v >> 7 & 3] << 8 | v & 0x7F
            self.loaded |= v == 0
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


def run(which, case):
    nor, bits, pss, crypt, fused, hurt = case
    r = random.Random(repr((bits, pss, fused)))
    key = base.KEYS[bits]
    public = bytes(bits // 8) if fused else key[0].to_bytes(bits // 8, 'big')
    image, sym = bc.G[which]
    vendor = image
    image = base.with_key(image[:-0x110] if sym else image, public, 16)
    n = struct.unpack_from('<H', nor, CUST + 8)[0]
    cust = base.with_key(nor[CUST:CUST + n], public, 0)
    cust += base.sign(cust, key, pss, r.randbytes(pss))
    n = struct.unpack_from('>I', nor, bc.UBOOT_AT + 12)[0]
    ub = signed.sbot(bytes(nor[bc.UBOOT_AT:bc.UBOOT_AT + 64 + n]), key, pss,
                     r.randbytes(pss), crypt, bc.UBOOT)

    def move(recs):
        for name, at, size in ((b'IPL_CUST', CUST, 0x8000), (b'UBOOT', IMAGE_AT, 0x80000)):
            struct.pack_into('<II', bc.f.named(recs, name), 20, at, size)
        return recs
    flash = bc.f.parts(nor, move)
    flash[CUST:CUST + len(cust)] = cust
    flash[IMAGE_AT:IMAGE_AT + len(ub)] = ub
    at = {'cust': CUST + 0x400, 'uboot': IMAGE_AT + 0x4000,
          'signature': IMAGE_AT + len(ub) - 0x80}.get(hurt)
    if at:
        flash[at] ^= 1
    if hurt == 'cust' and which == 'nochain':
        flash[IMAGE_AT + 0x4000] ^= 1
    strap = 0x21
    b = Engines(image, bond=0x10, dram_mb=128, strap=strap, fused_rsa=key[0],
                nor=bc.f.Flash(flash, p.W25Q128), regs={reg(0x101F, 0x70): 0x8000 * (bits == 4096)},
                delay={sym['delay_ticks']: 1} if sym else {IMI + image.index(DELAY_HEAD): 2})
    b.boot(sym['entry'] if sym else p.ENTRY, stops={bc.UBOOT: 'U-Boot'}, limit=150_000_000,
           light=sym['ddr_done'] if sym else {n: a for a, n in steps(vendor).items()}['late'])
    if b.err == 'U-Boot' and bytes(b.u.mem_read(bc.UBOOT, len(bc.G['uboot']))) != bc.G['uboot']:
        b.err = 'another U-Boot'
    return b


def setup(nor, build, keys):
    bc.setup(nor, build)
    base.KEYS.update(keys)
    base.run = run


def main():
    a = argparse.ArgumentParser()
    a.add_argument('nor')
    a.add_argument('build')
    a.add_argument('-v', action='store_true')
    a.add_argument('-k', default='')
    a = a.parse_args()
    nor = open(a.nor, 'rb').read()[:0x50000].ljust(0x1000000, b'\xff')
    keys = {bits: base.new_key(bits) for bits in (2048, 4096)}
    iv, cases = bytes(range(16, 32)), []
    for bits in (2048, 4096):
        for pss in (0, 32, 20):
            for fused in (0, 1):
                cases.append(('%d pss %d%s' % (bits, pss, ' fuse' * fused),
                              (nor, bits, pss, None, fused, None)))
        cases += [('%d pss %d damaged %s' % (bits, pss, hurt), (nor, bits, pss, None, 0, hurt))
                  for hurt in ('cust', 'uboot', 'signature') for pss in (0, 32)]
    for mode, select, slot in (('ecb', 4, 9), ('ctr', 8, 1), ('cbc', 8, 1), ('cbc', 1, 10),
                               ('cbc', 15, 8), ('ctr', 7, 12), ('cbc', 14, 7), ('cbc', 20, 9)):
        cases.append(('%s select %d' % (mode, select),
                      (nor, 2048, 0, (mode, select, slot, iv), 0, None)))
    jobs = [(n, w, c) for n, c in cases for w in ('everything', 'nochain') if a.k in n]
    bad = 0
    with ProcessPoolExecutor(4, initializer=setup, initargs=(nor, a.build, keys)) as ex:
        for name, which, why, used, uart in ex.map(base.check, jobs):
            bad += bool(why)
            if why or a.v:
                print('%s (%s): %s %s' % (name, which, ', '.join(why) or 'ok', used), flush=True)
            if a.v:
                print(uart)
    print('%u signed boots, %u differ' % (len(jobs), bad))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

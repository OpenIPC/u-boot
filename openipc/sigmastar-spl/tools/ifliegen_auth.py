#!/usr/bin/env python3
"""tools/ifado_auth.py for ifliegen, whose TF-A is signed as U-Boot is.

ifliegen_auth.py VENDOR-NOR.bin BUILD-DIR [-k TEXT] [-v]
"""
import random
import struct
import zlib

import ifado_auth as base
import ifliegen_bootcheck as bc
from bootcheck import uimage
from emu import IMI
from ifliegen_builds import DELAY

TFA_MOVED, IMAGE_AT = 0x80000, 0x100000


def sbot(inner, key, pss, salt, crypt=None, load=bc.UBOOT):
    """The 32 bytes before the signature are there for a plain image too."""
    inner += bytes(-len(inner) % 16)
    tail = b'SSTARSBT' + bytes(24)
    if crypt:
        mode, select, slot, iv = crypt
        inner = inner[:64] + base.aes(mode, base.fuse_key(slot), iv, inner[64:], True)
        tail = b'SSTARSBT' + bytes(2) + bytes([select, base.FLAG[mode]]) + bytes(4) + iv
    h = bytearray(uimage(inner + tail + base.sign(inner + tail, key, pss, salt), 0, load, load))
    h[32:64] = b'sbot'.ljust(32, b'\0')
    h[4:8] = bytes(4)
    h[4:8] = struct.pack('>I', zlib.crc32(h[:64]))
    return bytes(h)


class Engines(base.Engines, bc.LBoard):
    """The RSA memory has 128 words each for signature, exponent, key and result."""

    def wr(self, u, t, a, size, v, d):
        super().wr(u, t, a, size, v, d)
        if a == base.eng(0x22):
            self.at = (2, 0, 1, 3)[v >> 7 & 3] << 8 | v & 0x7F
            self.loaded |= v == 0


def run(which, case):
    nor, bits, pss, crypt, fused, hurt = case
    r = random.Random(repr((bits, pss, fused)))
    key = base.KEYS[bits]
    public = bytes(bits // 8) if fused else key[0].to_bytes(bits // 8, 'big')
    image, sym = bc.G[which]
    image = base.with_key(image[:-0x110] if sym else image, public, 16)
    n = struct.unpack_from('<H', nor, bc.CUST + 8)[0]
    cust = base.with_key(nor[bc.CUST:bc.CUST + n], public, 0)
    cust += base.sign(cust, key, pss, r.randbytes(pss))
    n = struct.unpack_from('>I', nor, bc.UBOOT_AT + 12)[0]
    ub = sbot(bytes(nor[bc.UBOOT_AT:bc.UBOOT_AT + 64 + n]), key, pss, r.randbytes(pss), crypt)
    n = struct.unpack_from('>I', nor, bc.TFA_AT + 12)[0]
    tfa = sbot(bytes(nor[bc.TFA_AT:bc.TFA_AT + 64 + n]), key, pss, r.randbytes(pss), crypt, bc.TFA)
    if hurt == 'tfa unsigned':
        tfa = bytes(nor[bc.TFA_AT:bc.TFA_AT + 64 + n])

    def move(recs):
        for name, at, size in ((b'IPL_CUST', bc.CUST, 0x8000), (b'TF_A', TFA_MOVED, 0x10000),
                               (b'UBOOT', IMAGE_AT, 0x80000)):
            struct.pack_into('<II', bc.named(recs, name), 20, at, size)
        return recs
    flash = bc.parts(nor, move)
    for at, data in ((bc.CUST, cust), (TFA_MOVED, tfa), (IMAGE_AT, ub)):
        flash[at:at + len(data)] = data
    at = {'cust': bc.CUST + 0x400, 'uboot': IMAGE_AT + 0x4000, 'signature': IMAGE_AT + len(ub) - 0x80,
          'tfa': TFA_MOVED + 0x2000}.get(hurt)
    if at:
        flash[at] ^= 1
    if hurt == 'cust' and which == 'nochain':
        flash[IMAGE_AT + 0x4000] ^= 1
    b = Engines(image, bc.Flash(flash, bc.W25Q128), strap=0x21, bond=0x09, dram_mb=128,
                efuse=[0] * 0x1E + [0x10 * (bits == 4096)], fused_rsa=key[0],
                delay=sym['delay_ticks'] if sym else {IMI + image.find(DELAY): 2})
    b.boot(IMI if sym else IMI + 0x20, limit=150_000_000)
    if b.err == 'U-Boot' and bytes(b.u.mem_read(bc.UBOOT, len(bc.G['uboot']))) != bc.G['uboot']:
        b.err = 'another U-Boot'
    if b.err == 'U-Boot' and not (b.tfa and b.tfa[1]):
        b.err = 'another TF-A'
    return b


HURT = ('cust', 'uboot', 'signature', 'tfa', 'tfa unsigned')
base.run = run


def check(job):
    """An unsigned TF-A is refused before the vendor's endless PSS loop, by both."""
    name, which, case = job
    if case[-1] != 'tfa unsigned':
        return base.check(job)
    v, o = run('vendor', case), run(which, case)
    bad = [] if v.err == o.err == 'halt' else ['ended %s / %s, not halt' % (v.err, o.err)]
    return name, which, bad, o.used, (v.uart + b'\n-- ours --\n' + o.uart).decode('latin1')


def setup(nor, build, keys):
    bc.setup(nor, build)
    base.KEYS.update(keys)
    base.run = run


def main():
    import argparse
    import sys
    from concurrent.futures import ProcessPoolExecutor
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
                  for hurt in HURT for pss in (0, 32)]
    for mode, select, slot in (('ecb', 4, 9), ('ctr', 8, 1), ('cbc', 8, 1), ('cbc', 1, 10),
                               ('cbc', 15, 8), ('ctr', 7, 12), ('cbc', 14, 7), ('cbc', 20, 9)):
        cases.append(('%s select %d' % (mode, select),
                      (nor, 2048, 0, (mode, select, slot, iv), 0, None)))
    jobs = [(n, w, c) for n, c in cases for w in ('everything', 'nochain') if a.k in n]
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

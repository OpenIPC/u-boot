#!/usr/bin/env python3
"""bootcheck.py VENDOR-NOR.bin BUILD-DIR [-v]: boot both chains to U-Boot in the board model.

VENDOR-NOR.bin is a stock OpenIPC boot image. BUILD-DIR has ipl.bin (default), everything/
(all options) and nochain/ (all but CHAIN_CUST), as `make`, `make everything` and
`make nochain` leave them.
"""
import argparse
import hashlib
import lzma
import os
import random
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                               UC_ARM_REG_SP)

from board import AES, GIC, Board, Nor
from compare import symbols
from emu import IMI
from profiles.infinity6c import EFUSE, Eyes

UBOOT, CUST = 0x23E00000, 0x23C00000
V_HALT = (0xA000099C, 0x23C00C64, 0xA0005B70, 0xA0005B9A)
ENTRY = 0x140
# last-transfer leftovers of the flash controllers, progress codes, fast read 0x0B or another load
SCRATCH = {0x0016, 0x1002, 0x1004}
CLOCKS = (0x1F001C81, 0x1F2070C8, 0x1F2071B4, *range(0x1F207200, 0x1F207300))
G = {}


def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = crc >> 1 ^ (0xA001 if crc & 1 else 0)
    return crc


def uimage(data, comp=3, load=0, entry=0):
    h = struct.pack('>7I4B32s', 0x27051956, 0, 0, len(data), load, entry, zlib.crc32(data),
                    17, 2, 2, comp, b'test')
    return h[:4] + struct.pack('>I', zlib.crc32(h)) + h[8:] + data


def sealed(entry):
    e = bytearray(entry)
    struct.pack_into('<I', e, 0x12C, zlib.crc32(e[:0x12C]))
    return bytes(e)


def chips(nor):
    at, out = 0xB000, []
    while nor[at:at + 16] == b'MSTARSEMIUSFDCIS':
        out.append(nor[at:at + ENTRY])
        at += ENTRY
    return out


def ident(entry):
    return entry[0x11:0x11 + entry[0x10]]


def parts(nor, change):
    n = bytearray(nor)
    t = n[0xA000:0xA800]
    size = struct.unpack_from('<I', t, 20)[0]
    recs = [bytearray(t[24 + i:56 + i]) for i in range(0, size, 32)]
    recs = change(recs)
    body = b''.join(recs)
    body = struct.pack('<I', len(body)) + body
    n[0xA000:0xA800] = (bytes(t[:16]) + struct.pack('<I', sum(body)) + body).ljust(0x800, b'\0')
    return n


def named(recs, name):
    return next(r for r in recs if bytes(r[:16]).rstrip(b'\0') == name)


def sig_result(nor, start, size):
    return hashlib.sha256(nor[start:start + size]).digest()


def run(which, nor, kw):
    nor = nor.ljust(0x1000000 if len(nor) <= 0x1000000 else 0x2000000, b'\xff')
    kw = dict(kw)
    vendor = which == 'vendor'
    img = bytes(nor[:0x9000]) if vendor else G[which][0]
    if not vendor:
        nor = bytearray(nor)
        nor[:0x9000] = img.ljust(0x9000, b'\xff')
    key = kw.pop('key', None)
    if key is not None:
        size = struct.unpack_from('<H', img, 8)[0]
        img = img[:size - 0x110] + key + img[size - 0x10:]
    sr, ear = kw.pop('sr', (0, 0, 0)), kw.pop('ear', 0)
    flash = Nor(nor, kw.pop('ident', b'\xef\x40\x18'), sr, ear)
    if not vendor:
        kw.pop('pll', None)
    b = Board(img, nor=flash, eyes=Eyes(random.Random(1)), dram_mb=128, **kw)
    stop = (UBOOT, *V_HALT) if vendor else (UBOOT, G[which][1]['halt'])
    b.boot(stop, limit=400_000_000)
    b.end = {hex(UBOOT): 'U-Boot'}.get(b.err, 'halt' if b.err in map(hex, stop) else b.err)
    return b


def last(log):
    out = {}
    for k, n, a, v in log:
        if k == 'W':
            for i in range(n):
                out[a + i] = v >> 8 * i & 0xFF
    return out


def regs_differ(v, o):
    a, b = last(v.log), last(o.log)
    return sorted({'%04x.%02x' % (x >> 9 & 0x7FFF, (x & 0x1FF) >> 2) if x >> 24 == 0x1F else '%x' % x
                   for x in set(a) | set(b) if a.get(x) != b.get(x)
                   and not (x >> 24 == 0x1F and x >> 9 & 0x7FFF in SCRATCH)})


def writes(b, pick):
    return [(a, v) for k, _, a, v in b.log if k == 'W' and pick(a)]


def check(job):
    name, which, nor, kw, want = job
    v, o = run('vendor', nor, kw), run(which, nor, kw)
    bad = []
    if o.end != want[1] or want[0] not in ('any', v.end):
        bad.append('ended %s / %s' % (v.end, o.end))
    if name.startswith('auth') and aes(v) != aes(o):
        bad.append('crypto engine sequence')
    if want == ('U-Boot', 'U-Boot') and not bad:
        a, b = (bytes(x.u.mem_read(UBOOT, G['size'])) for x in (v, o))
        if a != b or a != G['uboot']:
            bad.append('U-Boot in DRAM')
        bad += regs_differ(v, o)
        if v.nor.sr != o.nor.sr:
            bad.append('status registers %s / %s' % (v.nor.sr, o.nor.sr))
        if v.nor.ear != o.nor.ear:
            bad.append('upper half %d / %d' % (v.nor.ear, o.nor.ear))
        if name.startswith('gic') and writes(v, lambda x: x >> 24 == 0x16) != \
                writes(o, lambda x: x >> 24 == 0x16):
            bad.append('GIC writes')
        if writes(v, lambda x: x in CLOCKS) != writes(o, lambda x: x in CLOCKS) and \
                'raw' not in name:
            bad.append('flash clock sequence')
        if name.startswith('update') and which != 'default' and \
                v.nor.data[0x9000:] != o.nor.data[0x9000:]:
            bad.append('flash contents')
    if which == 'default' and bytes(o.nor.data[0x9000:]).rstrip(b'\xff') != nor[0x9000:]:
        bad.append('default build wrote flash')
    return name, which, bad, o.uart.decode('latin1')[-300:]


def aes(b):
    w = writes(b, lambda x: AES <= x < AES + 0x200)
    return w[:next((i for i, x in enumerate(w) if x[0] == AES + 0x9C), 0) + 1]


def jobs(nor):
    ok = ('U-Boot', 'U-Boot')
    r = random.Random(7)
    out = []
    stock = bytes(nor).rstrip(b'\xff')

    def add(name, image=nor, want=ok, builds=('default', 'everything', 'nochain'), **kw):
        for w in builds:
            out.append((name, w, bytes(image).rstrip(b'\xff'), kw, want))

    add('stock')
    for i, e in enumerate(x for x in chips(nor) if x[0x10]):
        n = bytearray(nor)
        n[0x9000:0x9140] = sealed(e)
        size = struct.unpack_from('<I', e, 0x2C)[0]
        big = bytes(n) + b'\xff' * max(0, size - len(n))
        sr = [r.getrandbits(8) & 0xFE for _ in range(3)]
        w = ('default', 'everything', 'nochain')[i % 3]
        add('chip %s' % ident(e).hex(), big, builds=(w,), ident=ident(e), sr=sr)
        add('update %s' % ident(e).hex(), builds=('nochain',) if i % 4 else ('default', 'nochain'),
            ident=ident(e), **{'sr': (0, 0, 0)}, want=('U-Boot', 'U-Boot')) \
            if ident(e) != b'\xef\x40\x18' else None
    for mhz in (53, 54, 85, 86, 103, 104, 107, 108, 133):
        e = bytearray(nor[0x9000:0x9140])
        e[0x20] = mhz
        n = bytearray(nor)
        n[0x9000:0x9140] = sealed(e)
        if mhz >= 54:
            add('clock %d' % mhz, n, builds=('default',))
    n = bytearray(nor)
    n[0x9034] |= 1
    n[0x9000:0x9140] = sealed(n[0x9000:0x9140])
    add('no dma', n, builds=('default',))
    for cmd, dummy in ((0x0B, 8), (0x3B, 8), (0xBB, 4), (0xEB, 6)):
        n = bytearray(nor)
        n[0x9100], n[0x9109] = cmd, dummy
        n[0x9000:0x9140] = sealed(n[0x9000:0x9140])
        add('read %02x' % cmd, n, builds=('default',))
    add('upper half left on', bytes(nor) + b'\xff' * (len(nor) - 1) + b'\0', ear=1,
        builds=('default',))
    add('unknown chip', ident=b'\x12\x34\x56', want=('halt', 'U-Boot'), builds=('default', 'nochain'))
    add('gic-600', iidr=0x0200043B)
    add('gic-600ae', iidr=0x0400043B, builds=('default',))
    for s in (0x02, 0x04, 0x20):
        add('strap %x' % s, strap=s, builds=('default', 'everything'))
    add('strap usb', strap=0x1000, want=('halt', 'halt'), builds=('default',))

    cust = bytes(nor[0x10000:0x10000 + struct.unpack_from('<H', nor, 0x10008)[0]])
    size = struct.unpack_from('>I', nor, 0x2000C)[0]
    ub = bytes(nor[0x20000:0x20040 + size])
    for probe in (0, 1):
        strap = 0x10 if probe else 0x4000
        lead = b'xx' + b'\t' * 8 if probe else b''
        kw = dict(strap=strap, uart_probe=probe)
        out.append(('serial %d' % probe, 'everything', stock,
                    dict(rx=lead + cust + lead + ub, **kw), ok))
        out.append(('serial-direct %d' % probe, 'default', stock,
                    dict(rx=lead + ub, **kw), ('any', 'U-Boot')))
    add('probe unanswered', uart_probe=1, builds=('default',))

    def two(good, size=0x80000):
        def change(recs):
            u = named(recs, b'UBOOT')
            u[17] = 1
            struct.pack_into('<I', u, 24, size)
            spare = bytearray(u)
            spare[16], spare[17], spare[18] = 1, 0, 0
            struct.pack_into('<I', spare, 20, 0x60000)
            struct.pack_into('<I', u, 20, 0x20000 if good else 0x80000)
            return recs + [spare]
        n = parts(nor, change)
        n[0x60000:0x60000 + len(ub)] = ub
        return n
    add('backup unused', two(True), builds=('default',))
    add('backup used', two(False), builds=('default',))
    add('backup used, small', two(False, 0x20000), want=('halt', 'U-Boot'), builds=('default',))

    def moved(recs):
        struct.pack_into('<I', named(recs, b'UBOOT'), 20, 0x70000)
        return recs
    n = parts(nor, moved)
    n[0x70000:0x70000 + len(ub)] = ub
    n[0x20000:0x30000] = b'\xff' * 0x10000
    add('partition moved', n)
    n = bytearray(nor)
    n[0xA000:0xB000] = b'\xff' * 0x1000
    add('no partition table', n, want=('halt', 'U-Boot'), builds=('default',))

    plain = lzma.decompress(ub[64:])
    z = zlib.compressobj(9, zlib.DEFLATED, -15)
    packed = z.compress(plain) + z.flush()
    for name, img in (('raw deflate', uimage(packed, 9)), ('raw stored', uimage(plain, 0)),
                      ('load address', uimage(ub[64:], 3, 0x23D80000, UBOOT))):
        n = parts(nor, lambda recs: [struct.pack_into('<II', named(recs, b'UBOOT'), 20,
                                                      0x100000, 0x80000), recs][1])
        n[0x100000:0x100000 + len(img)] = img
        add(name, n, builds=('nochain', 'everything') if 'deflate' in name else ('default',))

    fused = {0x1F203E64: 1, 0x1F203E68: 5}
    add('fused off', regs=fused, want=('halt', 'halt'), builds=('everything',))
    add('fused off, ignored', regs=fused, want=('halt', 'U-Boot'), builds=('default',))
    add('fused off 2', regs={0x1F203E64: 0x203, 0x1F203E74: 1}, want=('halt', 'halt'),
        builds=('everything',))

    digest = bytes(range(32))
    signed = bytearray(nor)
    c = len(cust)
    signed[0x10000 + c:0x10000 + c + 0x100] = random.Random(3).randbytes(256)
    s = struct.unpack_from('>I', signed, 0x2000C)[0]
    own = struct.unpack_from('<H', nor, 8)[0] - 0x110
    for good in (1, 0):
        for kind, key in (('image', bytes(nor[own:own + 0x100])), ('fuse', bytes(0x100))):
            kw = dict(strap=0x11, digest=digest, rsa=digest if good else digest[::-1], key=key)
            out.append(('auth %s key %d' % (kind, good), 'everything', bytes(signed).rstrip(b'\xff'), kw,
                        ok if good else ('halt', 'halt')))
            out.append(('own auth %s key %d' % (kind, good), 'nochain', bytes(signed).rstrip(b'\xff'), kw,
                        ('any', 'U-Boot' if good else 'halt')))
    return out


def setup(nor, build):
    n = bytes(nor)
    G['vendor'] = n[:0x9000]
    size = struct.unpack_from('>I', n, 0x2000C)[0]
    G['uboot'] = lzma.decompress(n[0x20040:0x20040 + size])
    G['size'] = len(G['uboot'])
    for name, d in (('default', ''), ('everything', 'everything'), ('nochain', 'nochain')):
        p = os.path.join(build, d, 'ipl')
        G[name] = open(p + '.bin', 'rb').read(), symbols(p + '.elf')


def fuse_call(call):
    """One call of the vendor's fuse routine against ours: writes, delays and result."""
    op, where, val = call
    img, sym = G['everything']
    got = []
    for code, at, delay in ((G['vendor'], 0xA0007510, 0xA000093C),
                            (img, sym['otp_service'], sym['delay_ticks'])):
        b = Board(code)
        b.poke(0x1F2030C8, 0xA7)
        b.u.hook_add(UC_HOOK_CODE, lambda u, a, s, d, b=b: b.log.append(
            ('D', 0, 0, u.reg_read(UC_ARM_REG_R0))), begin=delay, end=delay)
        for reg, x in ((UC_ARM_REG_SP, 0xA0017F00), (UC_ARM_REG_R0, op), (UC_ARM_REG_R1, where),
                       (UC_ARM_REG_R2, val), (UC_ARM_REG_LR, IMI + 0x3F001)):
            b.u.reg_write(reg, x)
        b.u.emu_start(at | 1, IMI + 0x3F000, count=3_000_000)
        got.append(([x for x in b.log if x[0] != 'R'], bytes(b.u.mem_read(0xA0010000, 0x120))))
    return call, got[0] == got[1], len(got[0][0])


def fuse_service(ex):
    r = random.Random(5)
    calls = [(op, f << 24 | off, val) for op in (1, 2) for f in range(0x30) for off in (0, 1, 9)
             for val in ((0, 1, 0x55, 0x1234, r.getrandbits(32)) if op == 1 else (0,))]
    res = list(ex.map(fuse_call, calls, chunksize=8))
    bad = [c for c, same, _ in res if not same]
    for op, where, val in bad[:3]:
        print('fuse service op %d where %x value %x differs' % (op, where, val))
    print('fuse service: %d calls, %d events, %d differ' % (len(res), sum(x[2] for x in res),
                                                            len(bad)))
    return len(bad)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('nor')
    p.add_argument('build')
    p.add_argument('-v', action='store_true')
    p.add_argument('-k', default='')
    a = p.parse_args()
    nor = open(a.nor, 'rb').read()
    nor = nor.ljust(0x1000000, b'\xff')
    setup(nor, a.build)
    todo = sorted((j for j in jobs(nor) if a.k in j[0]),
                  key=lambda j: (j[0] != 'no dma', not j[0].startswith('update')))
    bad = 0
    with ProcessPoolExecutor(min(24, os.cpu_count() or 1), initializer=setup, initargs=(nor, a.build)) as ex:
        for name, which, why, uart in ex.map(check, todo):
            if why:
                bad += 1
                print('%s (%s): %s' % (name, which, ', '.join(why)))
                if a.v:
                    print(uart)
        print('%d boots, %d differ' % (len(todo), bad))
        if not a.k:
            bad += fuse_service(ex)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

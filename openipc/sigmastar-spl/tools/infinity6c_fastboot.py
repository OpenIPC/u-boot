#!/usr/bin/env python3
"""Start Linux and an RTOS without U-Boot: the vendor's fastboot and dual-system chains
against openipl's FAST_BOOT builds, in the board model.

infinity6c_fastboot.py STOCK-NOR.bin VENDOR-DIR [--out DIR] [-k TEXT] [-v]

STOCK-NOR.bin gives the flash table; VENDOR-DIR has the vendor's ipl-*.bin and cust-*.bin.
"""
import argparse
import glob
import lzma
import os
import random
import re
import struct
import subprocess
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor

from unicorn import UC_HOOK_MEM_WRITE
from unicorn.arm_const import (UC_ARM_REG_C1_C0_2, UC_ARM_REG_CPSR, UC_ARM_REG_FPEXC,
                               UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2)

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board import FSP, Board, Nor  # noqa: E402
from bootcheck import parts, sealed, uimage  # noqa: E402
from compare import symbols  # noqa: E402
from profiles.infinity6c import Eyes  # noqa: E402

DRAM, LINUX, UBOOT = 0x20000000, 0x20008000, 0x23E00000
PAD = 0x1F207D44
TAGS_LEN = 0x500
KERNEL_AT, ROOTFS_AT, ENV_AT, ENV1_AT, RTOS_AT = 0x100000, 0x400000, 0x40000, 0x50000, 0x700000
VENDORS = {  # what is started, how one gets to U-Boot instead: option strings of the IPL_CUST
    (1, 1): (b'FBPL=1', b'BOOT=1'), (1, 2): (b'FBPL=1', b'BOOT=2'), (1, 3): (b'FBPL=1', b'BOOT=3'),
    (2, 1): (b'TTFF_NOR=1', b'BOOT=1'), (2, 2): (b'TTFF_NOR=1', b'BOOT=2', b'LZ4COMP=1'),
}
SHORT = bytes(16)  # the vendor reads that much too little of an RTOS in a uImage
G = {}


def lz4_block(d):
    """Greedy, with the format's rules on the last bytes."""
    out, seen, i, start = bytearray(), {}, 0, 0

    def put(lit, match, back):
        n = min(len(lit), 15) << 4 | min(match - 4, 15) if match else min(len(lit), 15) << 4
        out.append(n)
        if len(lit) >= 15:
            out.extend(b'\xff' * ((len(lit) - 15) // 255) + bytes([(len(lit) - 15) % 255]))
        out.extend(lit)
        if match:
            out.extend(struct.pack('<H', back))
            if match >= 19:
                out.extend(b'\xff' * ((match - 19) // 255) + bytes([(match - 19) % 255]))
    while i < len(d) - 12:
        k = d[i:i + 4]
        at, seen[k] = seen.get(k), i
        if at is None or i - at > 65535:
            i += 1
            continue
        n = 4
        while i + n < len(d) - 5 and d[at + n] == d[i + n]:
            n += 1
        put(d[start:i], n, i - at)
        i += n
        start = i
    put(d[start:], 0, 0)
    return bytes(out)


def lz4_frame(d, step=None, legacy=False, stored=False, size=False):
    if legacy:
        b = lz4_block(d)
        return struct.pack('<II', 0x184C2102, len(b)) + b
    out = struct.pack('<IBB', 0x184D2204, 0x68 if size else 0x60, 0x70)
    out += (struct.pack('<Q', len(d)) if size else b'') + b'\0'
    for i in range(0, len(d), step or len(d)):
        raw = d[i:i + (step or len(d))]
        b = lz4_block(raw)
        out += struct.pack('<I', 0x80000000 | len(raw)) + raw if stored and i else \
            struct.pack('<I', len(b)) + b
    return out + bytes(4)


def body(size, seed):
    r = random.Random(seed)
    words = [r.randbytes(r.randint(3, 40)) for _ in range(300)]
    out = bytearray(b'\x00\x00\xa0\xe1')
    while len(out) < size:
        out += r.choice(words)
    return bytes(out[:size])


def environment(pairs, size=0x1000, serial=None, good=True):
    d = b''.join(b'%s=%s\0' % (k.encode(), v.encode()) for k, v in pairs) + b'\0'
    d = d.ljust(size - (4 if serial is None else 5), b'\0')
    head = b'' if serial is None else bytes([serial])
    return struct.pack('<I', zlib.crc32(d) ^ (not good)) + head + d


def flash(stock, env, kernel=None, rtos=None, rootfs=b'', env1=None, table=True):
    def change(recs):
        env_rec = next(r for r in recs if bytes(r[:3]) == b'ENV')

        def rec(name, at, size):
            r = bytearray(env_rec)
            r[:16] = name.ljust(16, b'\0')
            struct.pack_into('<II', r, 20, at, size)
            return r
        out = [r for r in recs if r is not env_rec] + [rec(b'ENV', ENV_AT, 0x1000)]
        if env1 is not None:
            out.append(rec(b'ENV1', ENV1_AT, 0x1000))
        if kernel is not None:
            out.append(rec(b'KERNEL', KERNEL_AT, 0x300000))
        if rtos is not None:
            out.append(rec(b'RTOS', RTOS_AT, 0x200000))
        return out + [rec(b'rootfs', ROOTFS_AT, 0x300000)]
    n = parts(stock, change) if table else bytearray(stock)
    for at, x in ((ENV_AT, env), (ENV1_AT, env1), (KERNEL_AT, kernel), (RTOS_AT, rtos),
                  (ROOTFS_AT, rootfs)):
        if x:
            n[at:at + len(x)] = x
    return bytes(n)


class Machine(Board):
    """Newer loaders look for the second half of a 1 GiB DRAM."""

    def setup(self):
        super().setup()
        self.u.mem_map(0x40000000, 0x20000000)
        self.u.hook_add(UC_HOOK_MEM_WRITE, self.dram_wr, begin=0x40000000, end=0x5FFFFFFF)

    def wr(self, u, t, a, size, v, d):
        super().wr(u, t, a, size, v, d)
        if a >> 9 == FSP >> 9:
            self.booting = True


def start(which, what, nor, pad, key, entry, **kw):
    nor = bytearray(nor.ljust(0x1000000, b'\xff'))
    if which == 'vendor':
        ipl, cust = G['vendor'][what]
        nor[:0x9000] = ipl.ljust(0x9000, b'\xff')
        nor[0x10000:0x20000] = cust.ljust(0x10000, b'\xff')
        stop = []
    else:
        ipl, sym = G['ours'][what]
        nor[:0x9000] = ipl.ljust(0x9000, b'\xff')
        stop = [sym['halt']]
    b = Machine(ipl, nor=Nor(nor, b'\xef\x40\x18'), eyes=Eyes(random.Random(1)), dram_mb=128,
                rx=key, regs={PAD: pad}, **kw)
    b.u.reg_write(UC_ARM_REG_C1_C0_2, 0xF00000)
    b.u.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
    b.boot((entry, UBOOT, *stop), limit=600_000_000)
    r = b.u.reg_read
    b.end = {hex(entry): 'system', hex(UBOOT): 'U-Boot',
             **{hex(x): 'halt' for x in stop}}.get(b.err, b.err)
    b.state = (r(UC_ARM_REG_CPSR) & 0x3F, r(UC_ARM_REG_R0), r(UC_ARM_REG_R1), r(UC_ARM_REG_R2))
    return b


def tags(b, at):
    d, out, i = bytes(b.u.mem_read(at, TAGS_LEN)), [], 0
    while i + 8 <= len(d):
        n, t = struct.unpack_from('<II', d, i)
        if not n:
            return out + [(0, t)]
        out.append((t, d[i + 8:i + 4 * n].split(b'\0')[0] if t == 0x54410009 else d[i + 8:i + 4 * n]))
        i += 4 * n
    return out


def check(job):
    c = job
    v = start('vendor', c['what'], c['nor'], c['pad'], c['key'], c['entry'],
              **c['board']) if c['vendor'] else None
    o = start('ours', c['build'], c['nor'], c['pad'], c['key'], c['entry'],
              **c['board'])
    bad = []
    for who, b in (('vendor', v), ('ours', o)):
        if not b:
            continue
        if b.end != c['want']:
            bad.append('%s ended %s' % (who, b.end))
            continue
        if c['want'] != 'system':
            continue
        for at, d in c['memory']:
            if bytes(b.u.mem_read(at, len(d))) != d:
                x = bytes(b.u.mem_read(at, len(d)))
                i = next(i for i in range(len(d)) if x[i] != d[i])
                bad.append('%s: contents at %x+%x: %s for %s' % (who, at, i, x[i:i + 8].hex(),
                                                                 d[i:i + 8].hex()))
        t = c['entry'] - 0x8000 if c['what'][0] == 2 else DRAM
        got = tags(b, t)
        if got[-1] != (0, 0) or got[0] != (0x54410001, bytes(12)) or \
                [x[1] for x in got if x[0] == 0x54410009] != ([c['args']] if c['args'] else []):
            bad.append('%s: tags %s' % (who, got))
        if b.state[0] != 0x13 or c['what'][0] == 1 and b.state[1:] != (0, 0x572, DRAM):
            bad.append('%s: entered with %s' % (who, ' '.join(map(hex, b.state))))
    if v and not bad and c['want'] == 'system' and \
            v.u.mem_read(t, 0x20) != o.u.mem_read(t, 0x20):
        bad.append('tag layout')
    return c['name'], c['what'], bad, o.uart.decode('latin1')[-300:], bool(v), \
        v.uart.decode('latin1')[-300:] if v else ''


def cases(stock):
    out = []
    image, initrd = body(0x2A0000, 1), body(0x180000, 2)
    xz = lzma.compress(image, check=lzma.CHECK_CRC32)
    z = zlib.compressobj(9, zlib.DEFLATED, -15)
    deflate = z.compress(image) + z.flush()
    args = 'console=ttyS0,115200 root=/dev/ram rootwait'

    def add(name, what, nor, want='system', vendor=True, pad=0, key=b'', entry=LINUX, memory=(),
            args='', build=None, **board):
        out.append(dict(name=name, what=what, nor=nor, want=want, vendor=vendor, pad=pad, key=key,
                        entry=entry, memory=memory, args=args.encode(), build=build or what,
                        board=board))

    def env(*more):
        return environment([('bootdelay', '1'), ('bootargs', args), *more])

    linux = [(LINUX, image)]
    kernels = {'raw': uimage(image, 0, LINUX, LINUX), 'xz': uimage(xz, 3, LINUX, LINUX),
               'deflate': uimage(deflate, 9, LINUX, LINUX), 'no address': uimage(xz, 3, 0, 0)}
    ramdisk = (('initrd_high', '0x21000000'), ('initrd_size', '0x180000'))
    root = (0x21000000, initrd)
    for name, k in kernels.items():
        add('linux ' + name, (1, 1), flash(stock, env(*ramdisk), k, rootfs=initrd),
            memory=linux + [root], args=args)
    add('linux, no 0x', (1, 1), flash(stock, env(('initrd_high', '21000000'),
        ('initrd_size', '180000')), kernels['xz'], rootfs=initrd), memory=linux + [root], args=args)
    add('linux elsewhere', (1, 1), flash(stock, env(*ramdisk), uimage(xz, 3, 0x20108000, 0x20108000),
        rootfs=initrd), entry=0x20108000, memory=[(0x20108000, image)], args=args)
    add('linux, no arguments', (1, 1), flash(stock, environment([('bootargs', ''), *ramdisk]),
        kernels['xz'], rootfs=initrd), memory=linux)
    add('linux, spaces only', (1, 1), flash(stock, environment([('bootargs', '   '), *ramdisk]),
        kernels['xz'], rootfs=initrd), memory=linux)
    for key in (b'\n', b'\r', b'u'):
        add('key %r' % key, (1, 1), flash(stock, env(*ramdisk), kernels['xz'], rootfs=initrd),
            'U-Boot', key=key)
    add('another key', (1, 1), flash(stock, env(*ramdisk), kernels['xz'], rootfs=initrd), key=b'x',
        memory=linux, args=args)
    for pad in (0, 1, 0xFFFF, 0xFFFE):
        add('pad %x' % pad, (1, 2), flash(stock, env(*ramdisk), kernels['xz'], rootfs=initrd),
            'U-Boot' if pad & 1 else 'system', pad=pad, memory=linux, args=args)
    for v in ('0', '1', '01', '2', None):
        add('ota status %s' % v, (1, 3), flash(stock, env(*ramdisk, *(
            [('ota_upgrade_status', v)] if v is not None else [])), kernels['xz'], rootfs=initrd),
            'system' if v is None or v[0] == '0' else 'U-Boot', memory=linux, args=args)

    code = body(0x90000, 3)

    def rtk(to):
        return b'\x0a\0\0\xea' + bytes(28) + struct.pack('<IIII', 0x5F4B5452, len(code), 0, to) + code
    to = 0x23000000
    rargs = 'heap=1M loader=1'
    base = [('bootargs_rtos', rargs)]
    for what in ((2, 1), (2, 2)):
        add('rtos raw', what, flash(stock, environment(base), rtos=rtk(to)), entry=to,
            memory=[(to, rtk(to))], args=rargs)
        add('rtos uImage', what, flash(stock, environment(base), rtos=uimage(code + SHORT, 0, to, to)),
            entry=to, memory=[(to, code)], args=rargs)
        add('rtos moved', what, flash(stock, environment(base + [('rtos_base', '0x22800000')]),
            rtos=rtk(to)), entry=0x22800000, memory=[(0x22800000, rtk(to))], args=rargs)
        add('rtos, no arguments', what, flash(stock, environment([]), rtos=rtk(to)), entry=to,
            memory=[(to, rtk(to))])
    add('rtos pad', (2, 2), flash(stock, environment(base), rtos=rtk(to)), 'U-Boot', pad=1, entry=to)
    add('rtos key', (2, 1), flash(stock, environment(base), rtos=rtk(to)), 'U-Boot', key=b'u', entry=to)
    at = 0x23800000
    for name, d, vendor in (('frame', lz4_frame(code), 1), ('legacy', lz4_frame(code, legacy=True), 1),
                            ('blocks', lz4_frame(code, 0x10000), 0),
                            ('stored blocks', lz4_frame(code, 0x10000, stored=True), 0),
                            ('with size', lz4_frame(code, size=True), 0)):
        add('rtos lz4 ' + name, (2, 2), flash(stock, environment(base), rtos=uimage(
            d + SHORT * vendor, 5, at, to)), vendor=vendor, entry=to, memory=[(to, code)], args=rargs)

    add('ours: rtos uImage to its last byte', (2, 1), flash(stock, environment(base),
        rtos=uimage(code, 0, to, to)), vendor=False, entry=to, memory=[(to, code)], args=rargs)

    k = kernels['xz']
    broken = bytearray(k)
    broken[-100] ^= 1
    add('ours: kernel damaged', (1, 1), flash(stock, env(), bytes(broken)), 'U-Boot', False)
    add('ours: no kernel', (1, 1), flash(stock, env(), b'\xff' * 64), 'U-Boot', False)
    add('ours: kernel onto the loader', (1, 1), flash(stock, env(), uimage(xz, 3, 0x22800000,
        0x22800000)), 'U-Boot', False)
    add('ours: kernel outside DRAM', (1, 1), flash(stock, env(), uimage(image, 0, 0x27F00000,
        0x27F00000)), 'U-Boot', False)
    add('ours: initrd outside DRAM', (1, 1), flash(stock, env(('initrd_high', '0x28000000')), k),
        'U-Boot', False)
    add('ours: no initrd', (1, 1), flash(stock, env(), k), vendor=False, memory=linux, args=args)
    add('ours: variables', (1, 1), flash(stock, environment([('bootargs', 'mem=${osmem} a\\${no}b \\${osmem}'),
        ('osmem', '40M')]), k), vendor=False, memory=linux, args='mem=40M ab 40M')
    add('ours: environment damaged', (1, 1), flash(stock, environment([('bootargs', 'x')], good=False),
        k), vendor=False, memory=linux)
    n = bytearray(flash(stock, environment([('bootargs', args)], 0x10000), table=False))
    n[0x50000:0x50000 + len(k)] = k
    add("ours: OpenIPC's layout", (1, 1), bytes(n), vendor=False, memory=linux, args=args)
    digest = bytes(range(32))
    signed = xz + bytes(-len(xz) % 16)
    signed = uimage(signed, 3, LINUX, LINUX) + bytes(256)
    for name, rsa in (('good', digest), ('bad', digest[::-1])):
        add('ours: signature ' + name, (1, 1), flash(stock, env(), signed), 'system' if rsa is digest
            else 'halt', False, memory=linux, args=args, build=(1, 1, 'signed'), strap=0x11,
            digest=digest, rsa=rsa)
    broken = lz4_frame(code)
    add('ours: lz4 damaged', (2, 2), flash(stock, environment(base), rtos=uimage(
        broken[:11] + b'\xf0\xff\xff\xff' + broken[15:], 5, at, to)), 'U-Boot', False, entry=to)
    add('ours: lz4 cut', (2, 2), flash(stock, environment(base), rtos=uimage(
        broken[:-1000], 5, at, to)), 'U-Boot', False, entry=to)

    def two(a, b, sa, sb, **kw):
        return flash(stock, environment([('bootargs', a)], serial=sa, **kw), k,
                     env1=environment([('bootargs', b)], serial=sb))
    for name, n, got in (('first newer', two('one', 'two', 5, 4), 'one'),
                         ('second newer', two('one', 'two', 5, 6), 'two'),
                         ('wrapped', two('one', 'two', 255, 0), 'two'),
                         ('first damaged', two('one', 'two', 9, 1, good=False), 'two')):
        add('ours: two environments, ' + name, (1, 1), n, vendor=False, memory=linux, args=got,
            build=(1, 1, 'dual'))
    return out


def setup(vendor, out):
    files = {x: open(x, 'rb').read() for x in glob.glob(vendor + '/*.bin')}

    def pick(kind, words):
        return next(d for x, d in sorted(files.items()) if '/' + kind in x and b'SPINOR=1' in d and
                    all(w in d for w in words) and b'NO_ERR_MSG' not in d and b'IDAC' not in d and
                    b'MCPMEM' not in d)
    G['vendor'] = {k: (pick('ipl-', w), pick('cust-', w)) for k, w in VENDORS.items()}
    G['ours'] = {k: (open(d + '/ipl.bin', 'rb').read(), symbols(d + '/ipl.elf'))
                 for k, d in builds(out).items()}


def builds(out):
    r = {k: '%s/fast-%d-%d' % (out, *k) for k in VENDORS}
    r[1, 1, 'dual'] = out + '/fast-dual'
    r[1, 1, 'signed'] = out + '/fast-signed'
    return r


def compile_all(out):
    for k, d in builds(out).items():
        c = 'FAST_BOOT=%d FAST_BOOT_ESCAPE=%d INFLATE=1 LZ4=%d ENV_DUAL=%d AUTH=%d HW_REV=3 FAST_INIT=1' % (
            k[0], k[1], k[0] == 2, 'dual' in k, 'signed' in k)
        subprocess.run(['make', '-s', 'SOC=infinity6c', 'OUT=' + d, 'CONFIG=' + c], check=True,
                       stdout=subprocess.DEVNULL)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('nor')
    p.add_argument('vendor')
    p.add_argument('--out', default='build/infinity6c-builds')
    p.add_argument('-k', default='')
    p.add_argument('-v', action='store_true')
    a = p.parse_args()
    compile_all(a.out)
    stock = open(a.nor, 'rb').read().ljust(0x1000000, b'\xff')
    todo = [c for c in cases(stock) if a.k in c['name']]
    bad = both = 0
    with ProcessPoolExecutor(8, initializer=setup, initargs=(a.vendor, a.out)) as ex:
        for name, what, why, uart, vendor, theirs in ex.map(check, todo):
            both += vendor
            if a.v or why:
                print('%-40s %s %s' % (name, what, ', '.join(why) or 'ok'))
            if why:
                bad += 1
                print('  ours:   %r\n  vendor: %r' % (uart, theirs))
    print('%d starts, %d of them also of the vendor chain, %d differ' % (len(todo), both, bad))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

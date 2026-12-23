#!/usr/bin/env python3
"""sd_usb_check.py VENDOR_DIR: our USB loader against the vendor's updater for infinity6c.

Both run in Unicorn behind a model of the MUSB device controller with a host that speaks the
mask ROM's protocol: bulk-only transport, command E8. The host's view and the register writes
of both are compared, then ours alone meets a host that does things wrong.
"""
import argparse
import hashlib
import os
import struct
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor

from sd_check import BASE, FILE, build, differ, payload
from sd_model import DRAM, Bench

CORE = 0x1F284A00
UPDATER, UPDATER_MAIN = 'infinity6c/ipl-f60d3854.bin', 0xA000777C
ROM_STATE = 0xA0014000
FADDR, INTR_TX, INTR_RX, INTR_USB, GATE = 0x00, 0x02, 0x04, 0x0A, 0x8A
CSR0, COUNT0, TX_CSR, RX_CSR, RX_COUNT = 0x102, 0x108, 0x112, 0x126, 0x128
NOISE = INTR_TX, INTR_RX, INTR_USB, 0x0B
STALL = 'stall'


def at(n):
    return CORE + (n & ~1) * 2 + (n & 1)


class Usb(Bench):
    """host: a generator of ('out', bytes), ('in', length), ('setup', 8 bytes) or ('reset',)."""

    def __init__(self, image, base, host, configured=True, **k):
        super().__init__(image, base, **k)
        self.reg = {n: 0 for n in range(0x140)}
        self.reg[FADDR], self.gate = 5 * configured, configured
        self.fifo_in = {0: bytearray(), 1: bytearray()}
        self.fifo_out = {0: bytearray(), 2: bytearray()}
        self.talk, self.want, self.done, self.seen = host, None, False, []
        self.step_host(None)

    def step_host(self, result):
        try:
            self.want = self.talk.send(result)
            self.part, self.sent = bytearray(), 0
            self.stage = 'start'
        except StopIteration:
            self.want, self.done = None, True
        except AssertionError as e:
            self.want = None
            self.log.append((self.us, 'E', 'host: %s' % e, 0, 0))

    def finish(self, result):
        self.seen.append((self.want[0], result))
        self.step_host(result)

    def step(self):
        r, w = self.reg, self.want
        if not w:
            return
        if w[0] == 'reset':
            r[INTR_USB] |= 4
            r[FADDR] = 0
            self.gate = False
            self.finish(None)
        elif w[0] == 'setup':
            self.setup(w[1])
        elif w[0] == 'out':
            if r[RX_CSR] & 0x20:
                r[RX_CSR] = r[RX_CSR] & ~0x20 | 0x40
                r[INTR_RX] |= 4
                self.finish(STALL)
            elif not r[RX_CSR] & 1 and self.sent and self.sent >= len(w[1]):
                self.finish(None)
            elif not r[RX_CSR] & 1 and self.gate:
                p = w[1][self.sent:self.sent + 512]
                self.sent += len(p)
                self.fifo_out[2][:] = p
                r[RX_COUNT] = len(p)
                r[RX_CSR] |= 1
                r[INTR_RX] |= 4
                self.gate = False
                r[GATE + 1] &= ~0x40
        elif w[0] == 'in':
            if r[TX_CSR] & 0x10:
                r[TX_CSR] = r[TX_CSR] & ~0x10 | 0x20
                r[INTR_TX] |= 2
                self.finish(STALL)
            elif r[TX_CSR] & 1:
                p = bytes(self.fifo_in[1])
                self.fifo_in[1].clear()
                self.part += p
                r[TX_CSR] &= ~3
                r[INTR_TX] |= 2
                if len(p) < 512 or len(self.part) >= w[1]:
                    self.finish(bytes(self.part))

    def setup(self, s):
        r = self.reg
        n = struct.unpack('<H', s[6:])[0] if s[0] & 0x80 else 0
        if self.stage == 'start':
            if not r[CSR0] & 5:
                self.fifo_out[0][:] = s
                r[COUNT0] = 8
                r[CSR0] |= 1
                r[INTR_TX] |= 1
                self.stage = 'sent'
        elif r[CSR0] & 0x20:
            r[CSR0] = r[CSR0] & ~0x22 | 4
            r[INTR_TX] |= 1
            self.finish(STALL)
        elif r[CSR0] & 1:
            return
        elif not n:
            self.finish(b'')
        elif r[CSR0] & 2:
            p = bytes(self.fifo_in[0])
            self.fifo_in[0].clear()
            self.part += p
            r[CSR0] &= ~2
            r[INTR_TX] |= 1
            if len(p) < 64 or len(self.part) >= n:
                self.finish(bytes(self.part))

    def where(self, a):
        o = a - CORE
        return (o >> 1 & ~1) + (o & 1) if 0 <= o < 0x280 else None

    def rd(self, u, t, a, size, v, d):
        n = self.where(a)
        if n is None:
            return super().rd(u, t, a, size, v, d)
        if 0x20 <= n < 0x30:
            f = self.fifo_out.get((n - 0x20) // 4)
            b = bytes(f[:size]) if f else b''
            if len(b) < size:
                self.log.append((self.us, 'E', 'FIFO underrun', n, size))
            del f[:size]
            u.mem_write(a, b.ljust(size, b'\0'))
            return
        self.tick()
        self.step()
        v = self.reg[n] if n in (COUNT0, RX_COUNT) or size == 1 else \
            self.reg[n] & 0xFF | (self.reg.get(n + 1, 0) & 0xFF) << 8
        u.mem_write(a, v.to_bytes(4, 'little')[:size])

    def wr(self, u, t, a, size, v, d):
        n = self.where(a)
        if n is None:
            return super().wr(u, t, a, size, v, d)
        v &= (1 << 8 * size) - 1
        if 0x20 <= n < 0x30:
            f = self.fifo_in[(n - 0x20) // 4]
            f += v.to_bytes(4, 'little')[:size]
            if len(f) > (512 if n > 0x23 else 64):
                self.log.append((self.us, 'E', 'FIFO overrun', n, len(f)))
            return
        r = self.reg
        if n not in NOISE and n != CSR0:
            self.quiet = 0
        if n not in NOISE:
            self.log.append((self.us, 'U', n, v, size))
        if n in (INTR_TX, INTR_RX, INTR_USB):
            r[n] &= ~v
        elif n == CSR0:
            keep = r[n] & 0x15
            keep &= ~(v >> 6 & 1) & ~(v >> 3 & 0x10)
            r[n] = keep & (v | ~4) | v & 0x2A
        elif n == TX_CSR:
            r[n] = v & 0x11 | r[n] & v & 0x20 | r[n] & 2
            if size == 2:
                r[n + 1] = v >> 8
            if v & 8:
                self.fifo_in[1].clear()
        elif n == RX_CSR:
            r[n] = r[n] & v & 0x41 | v & 0x20
        else:
            for i in range(size):
                r[n + i] = v >> 8 * i & 0xFF
            if n == GATE:
                self.gate = bool(v & 0x4000)


def cbw(cdb, length, into, tag=1):
    return struct.pack('<IIIBBB', 0x43425355, tag, length, 0x80 * into, 0, len(cdb)) + \
        cdb.ljust(16, b'\0')


def e8(sub, n):
    return bytes([0xE8, sub, 0, 0, 0, 0]) + struct.pack('>I', n)


class Tag:
    n = 0x1000


def bot(cdb, out=None, into=0, tag=Tag):
    """One command; returns data and the status wrapper, clearing halts as a host does."""
    tag.n += 1
    length = len(out) if out is not None else into
    yield 'out', cbw(cdb, length, bool(into), tag.n)
    data = None
    if out:
        data = yield 'out', out
        if data == STALL:
            yield 'setup', bytes([2, 1, 0, 0, 2, 0, 0, 0])
    elif into:
        data = yield 'in', into
        if data == STALL:
            yield 'setup', bytes([2, 1, 0, 0, 0x81, 0, 0, 0])
    csw = yield 'in', 13
    if csw == STALL or len(csw) != 13 or csw[:8] != struct.pack('<II', 0x53425355, tag.n):
        raise AssertionError('CSW %r' % (csw,))
    return data, csw[12]


def info(data, digest=None):
    return struct.pack('<II', 0x23C00000, len(data)) + (digest or hashlib.md5(data).digest())


def upload(data, chunk=0x8000, digest=None):
    yield from bot(e8(1, 24), out=info(data, digest))
    for i in range(0, len(data), chunk):
        p = data[i:i + chunk]
        yield from bot(e8(4 if i + chunk >= len(data) else 1, len(p)), out=p)
    for _ in range(50):
        d, _s = yield from bot(e8(2, 4), into=4)
        if d[0] == 0x0D:
            return d
    raise AssertionError('no status')


def enumerate_it():
    yield 'reset',
    yield 'setup', bytes([0x80, 6, 0, 1, 0, 0, 64, 0])
    yield 'setup', bytes([0, 5, 9, 0, 0, 0, 0, 0])
    for kind, n in ((1, 18), (6, 10), (2, 9), (2, 255), (4, 9)):
        yield 'setup', bytes([0x80, 6, 0, kind, 0, 0, n, 0])
    yield 'setup', bytes([0, 9, 1, 0, 0, 0, 0, 0])
    yield 'setup', bytes([0x80, 8, 0, 0, 0, 0, 1, 0])
    yield 'setup', bytes([0xA1, 0xFE, 0, 0, 0, 0, 1, 0])


def probe():
    yield from bot(bytes([0x12, 0, 0, 0, 36, 0]), into=36)
    yield from bot(bytes(6))
    yield from bot(bytes([3, 0, 0, 0, 18, 0]), into=18)
    yield from bot(bytes([0x28]) + bytes(9), into=512)
    yield from bot(bytes([3, 0, 0, 0, 18, 0]), into=18)


def uimage(n, seed=9):
    d = payload(n - 64, seed)
    # not a uImage type the updater unpacks
    return struct.pack('>7I4B32s', 0x27051956, 0, 0, len(d), 0, 0, 0, 17, 2, 5, 0, b'') + d


GOOD = uimage(150001)


def script(what):
    Tag.n = 0x1000
    if what == 'reset':
        yield from enumerate_it()
    if what == 'probe':
        yield from probe()
    if what == 'signature':
        yield from bot(e8(1, 256), out=bytes(256))
    if what == 'tail of 31':
        return (yield from upload(uimage(0x8000 + 31), chunk=0x8000))
    if what == 'wrong MD5':
        d = yield from upload(GOOD, digest=bytes(16))
        assert d[1] == 1, d
    if what == 'too big':
        yield from bot(e8(1, 24), out=struct.pack('<II', 0, 1 << 28) + bytes(16))
    if what == 'too much':
        yield from bot(e8(1, 24), out=info(GOOD[:1000]))
        _, s = yield from bot(e8(1, 0x1000), out=GOOD[:0x1000])
        assert s == 1
    if what == 'reset inside':
        yield from bot(e8(1, 24), out=info(GOOD))
        yield from bot(e8(1, 0x8000), out=GOOD[:0x8000])
        yield 'out', cbw(e8(1, 0x8000), 0x8000, False)
        yield 'out', GOOD[:512]
        yield from enumerate_it()
    if what == 'junk':
        yield 'out', b'hello'
        yield 'out', cbw(e8(1, 24), 24, False)[:30] + b'!!'
    if what == 'silent':
        return
    if what == 'short of data':
        yield from bot(e8(1, 24), out=info(GOOD))
        yield from bot(e8(4, 1000), out=GOOD[:1000])
        d, _ = yield from bot(e8(2, 4), into=4)
        assert d[:2] == b'\x0d\x01', d
    return (yield from upload(GOOD, 0x4000 if what == 'small chunks' else 0x8000))


def regs(x):
    out = []
    for _, k, n, v, size in x.log:
        if k == 'E':
            out.append(('error', n, v, size))
        elif k == 'U' and (not out or out[-1] != (n, v)):
            out.append((n, v))
    return out


def rom_state():
    s = bytearray(0x148)
    s[0x27], s[0x25], s[0x29] = 4, 1, 5
    s[0x54] = s[0x56] = 2
    s[0x42] = 0x40
    s[0x19] = 0xFF
    p = 0x20008000
    s[0xE8 - 8:0xE8] = bytes(8)
    struct.pack_into('<III', s, 0x0C, p + 0x108, p + 0xE8, p + 0x118)
    return bytes(s)


def run_vendor(root, what):
    x = Usb(open(os.path.join(root, UPDATER), 'rb').read(), 0xA0000000, script(what), what != 'cold',
            stop={0xA0007E40: 'started'}, limit=20_000_000)
    x.u.mem_write(ROM_STATE, rom_state())
    x.run(UPDATER_MAIN | 1, sp=0xA0030000, cpsr=0x1F3)
    return x


def run_ours(image, store, what):
    x = Usb(image, BASE, script(what), what != 'cold', limit=60_000_000)
    x.u.mem_write(0x23300000, b'UBOOT\0')
    x.run(BASE | 1, sp=0x23380000, args=(0x23300100, store, 0x23300000, FILE), cpsr=0x1F3,
          back=0x233F0000)
    x.result = struct.unpack('<iiiII', x.u.mem_read(0x23300100, 20))
    return x


SAME = 'plain', 'small chunks', 'reset', 'probe'
ALONE = SAME + ('signature', 'tail of 31', 'wrong MD5', 'too big', 'too much', 'reset inside',
                'junk', 'short of data', 'silent')


def compare(job):
    root, image, store, what = job
    v, o = run_vendor(root, what), run_ours(image, store, what)
    return what, v.err, o.err, v.seen, o.seen, regs(v), regs(o)


def alone(job):
    image, store, what = job
    x = run_ours(image, store, what)
    want = uimage(0x8000 + 31) if what == 'tail of 31' else GOOD
    got = bytes(x.u.mem_read(FILE, len(want)))
    if what == 'silent':
        ok = x.err == 'back' and x.result[0]
    else:
        ok = x.err == 'back' and not any(x.result[:3]) and x.result[4] == len(want) and \
            got == want and x.done and not any(e[1] == 'E' for e in x.log)
    return what, ok, (x.err, x.result, x.done, x.us, x.seen[-3:], x.uart.decode('latin1'),
                      [e for e in x.log if e[1] == 'E'][:3])


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    p.add_argument('vendor')
    p.add_argument('--cross', default='arm-linux-gnueabihf-')
    p.add_argument('-j', type=int, default=8)
    p.add_argument('-v', action='store_true')
    a = p.parse_args()
    bad = lost = 0
    with tempfile.TemporaryDirectory() as out, ProcessPoolExecutor(a.j) as pool:
        built = build('infinity6c', out, a.cross, store='usb_store')
        for what, ve, oe, vs, o_s, vr, o_r in pool.map(compare, [(a.vendor, *built, w)
                                                                 for w in SAME]):
            d, e = differ(vs, o_s), differ(vr, o_r)
            ok = not d and not e and (ve, oe) == ('started', 'back')
            bad += not ok
            if not ok or a.v:
                print(what, 'vendor', ve, 'ours', oe, len(vs), 'transfers', len(vr), 'writes')
                print('  host', d, '\n  registers', e)
        print('%d sessions against the vendor: %d differ' % (len(SAME), bad))
        for what, ok, more in pool.map(alone, [(*built, w) for w in ALONE]):
            lost += not ok
            if not ok or a.v:
                print(what, ok, more)
        print('%d sessions of ours: %d failed' % (len(ALONE), lost))
    sys.exit(bool(bad or lost))


if __name__ == '__main__':
    main()

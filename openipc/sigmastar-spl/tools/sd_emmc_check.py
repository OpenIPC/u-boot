#!/usr/bin/env python3
"""sd_emmc_check.py VENDOR_DIR [family...]: our eMMC boot-partition loader against the vendor's.

Both run in Unicorn with an eMMC behind the registers (sd_model.py), up to the job that reads
the boot partition. Compared: pad and clock writes and waits over 100 us in order, card
commands, and the host's registers at each command. Then ours loads U-Boot from the vendor's
layout, and meets missing and broken parts.
"""
import argparse
import os
import struct
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor

from sd_check import BASE, FILE, STRAP, background, build, differ, payload
from sd_model import RIU, Bench, Card, bank, name

PLATFORM = (0x101E, 0x103C, 0x103E, 0x103F, 0x1038, 0x1104, 0x1133, 0x1135)
CORNER = 0x1F203F00
START = 0xFFFFFFFA
WIDE, NARROW = 0x88, 0x408
SHMEM = 0x22440000, struct.pack('<4I', 0x2E4D4853, 0, 0x22800000, 0x23000000) + bytes(256)
# image, base, host, straps, bit of CORNER, for some a function: entry, arguments, stack, return
VENDOR = {
    'infinity6c': ('infinity6c/ipl-3683a2be.bin', 0xA0000000, 0x1410, (NARROW,), 2,
                   0xA0001BC8, (), 0xA0030000, 0xA003F000),
    'pioneer5': ('pioneer5/cust-fce823c8.bin', 0x23C00000, 0x1410, (NARROW, WIDE), 1),
    'infinity7': ('infinity7/cust-91a01297.bin', 0x23C00000, 0x141A, (NARROW, WIDE), 2),
    'infinity6e': ('infinity6e/cust-6ea76e68.bin', 0x23C00000, 0x1413, (8, WIDE), 0),
    'mercury6': ('mercury6/cust-61d4773a.bin', 0x23C00000, 0x1410, (NARROW, WIDE), 0),
    'ifliegen': ('ifliegen/cust-47c07ac3.bin', 0x22400000, 0x1413, (NARROW, WIDE), 2,
                 0x224038F8, (2, 0, 0, 0x2000), 0x2243E000, 0x2243F000),
    'iford': ('iford/cust-3da5d1ea.bin', 0x22400000, 0x1413, (NARROW,), 2,
              0x224021E4, (2, 0, 0, 0x2000), 0x2243E000, 0x2243F000),
}
# these two read as many blocks as the header in IMI says
BY_HEADER = 'infinity6e', 'mercury6'
HOST = 0x01, 0x07, 0x0A, 0x0B, 0x0C, 0x0E, 0x0F, 0x12, 0x13, 0x19, 0x20, 0x21, 0x22, 0x37, 0x63
HOST_DATA = 0x05, 0x06, 0x08, 0x09


class UpToStart(Card):
    """Stops the code at the job that reads the boot partition."""
    bench = None

    def command(self, idx, arg):
        r = super().command(idx, arg)
        if arg == START:
            self.bench.err = 'read'
            self.bench.u.emu_stop()
        return r


def stage(size, tf_a=False, uboot=300000, cust=True, gap=0x100):
    """IPL, IPL_CUST, U-Boot as an IPLX image has them, each stage with room for a signature."""
    def ipl(magic, n, seed):
        return struct.pack('<III', 0xEA000006, magic, n) + payload(n - 12 + gap, seed)

    def uimage(n, system, seed):
        return struct.pack('>7I4B32s', 0x27051956, 0, 0, n, 0, 0, 0, system, 2, 5, 0, b'') + \
            payload(n, seed)
    u = uimage(uboot, 17, 3)
    d = ipl(0x5F4C5049, 0x5600, 1) + (ipl(0x4E4C5049, 0x6123, 2) if cust else b'') + \
        (uimage(70001, 25, 4) + bytes(gap if gap == 0x200 else 0) if tf_a else b'') + u
    return d.ljust(size, b'\xff')[:size], u


def fresh(family, seed, strap, corner):
    regs = {a: v for a, v in background(seed, {}).items()}
    pick = background(seed + 100, {})
    regs.update({bank(b, n): pick[bank(0x103C, n)] for b in (0x103F, 0x1104, 0x1135)
                 for n in range(128)})
    if seed < 2:
        regs = {a: 0xFFFF * seed for a in regs}
    regs.update({STRAP: strap, CORNER: corner, bank(0x1018, 0): 0})
    return regs


def bench(image, base, card, host, regs, strap, limit):
    x = Bench(image, base, card, host, regs, limit=limit)
    x.boot_width = 8 if strap == WIDE else 4
    x.busy = 0xC
    if isinstance(card, UpToStart):
        card.bench = x
    return x


def ours(image, store, host, regs, strap, card, limit=100_000_000, stuck=0):
    x = bench(image, BASE, card, host, regs, strap, limit)
    x.stuck = stuck
    x.u.mem_write(0x23300000, b'UBOOT\0')
    x.run(BASE | 1, sp=0x23380000, args=(0x23300100, store, 0x23300000, FILE), cpsr=0x1F3,
          back=0x233F0000)
    x.result = struct.unpack('<iiiII', x.u.mem_read(0x23300100, 20))
    return x


def vendor(root, family, regs, strap, card):
    v = VENDOR[family]
    x = bench(open(os.path.join(root, v[0]), 'rb').read(), v[1], card, v[2], regs, strap,
              20_000_000)
    if len(v) == 5:
        return x.run()
    if v[1] == 0x22400000:
        x.u.mem_write(0x22420000, bytes(0x20000))
        x.u.mem_write(*SHMEM)
        x.u.mem_write(v[7], struct.pack('<I', 0x23000000))
    return x.run(v[5] | 1, sp=v[7], args=v[6], cpsr=0x1F3, back=v[8])


def before(x, regs):
    """Splits off what the vendor's code does before it turns to the eMMC."""
    first = min(i for i, e in enumerate(x.log) if e[1] == 'W' and x.host <= e[2] < x.host + 0x200)
    regs = dict(regs)
    regs.update({e[2]: e[3] for e in x.log[:first] if e[1] == 'W' and e[2] in regs})
    x.log = x.log[first:]
    return regs


def story(x, regs, family):
    seen, host, out, last = dict(regs), {}, [], 0
    for t, kind, a, b, c in x.log:
        if t - last > 100 and out:
            out.append(('wait', t - last))
        last = t
        if kind == 'E':
            out.append(('error', a))
        elif kind == 'C':
            regs_now = {n: host.get(n, 'as it was')
                        for n in HOST + (HOST_DATA if b == START else ())}
            if b != START and regs_now[0x0B] != 'as it was':
                regs_now[0x0B] &= ~6
            if b == START and family in BY_HEADER:
                for n in (0x05, 0x06, 0x08):
                    del regs_now[n]
            out.append(('command', a, b, tuple(sorted(regs_now.items()))))
        elif x.host <= a < x.host + 0x200:
            n = (a - x.host) // 4
            if n == 0x0E and host.get(n, 0) != b:
                out.append(('write', name(a), b))
            host[n] = b
        elif (a - RIU) >> 9 in PLATFORM or a == bank(0x1413, 0x30):
            if seen.get(a) != b:
                w = ('write', name(a), b)
                if out and out[-1][:2] == w[:2]:
                    out[-1] = w
                else:
                    out.append(w)
            seen[a] = b
    return out


def compare(job):
    root, family, image, store, seed, strap, corner = job
    regs = fresh(family, seed, strap, corner)
    data = stage(4 << 20)[0]
    a, b = UpToStart(bytes(1 << 20), 'mmc', data), UpToStart(bytes(1 << 20), 'mmc', data)
    v = vendor(root, family, regs, strap, a)
    regs = before(v, regs)
    o = ours(image, store, VENDOR[family][2], regs, strap, b)
    return job[1:2] + job[4:], story(v, regs, family), story(o, regs, family), v.err, o.err


CASES = {
    'plain': {},
    'TF-A before U-Boot': dict(tf_a=True),
    'no IPL_CUST': dict(cust=False),
    'no signatures': dict(gap=0, tf_a=True),
    'long signatures': dict(gap=0x200, tf_a=True),
    'second try': dict(card='late'),
    'no eMMC': dict(card=None, bad=True),
    'no boot mode': dict(card=dict(boot_mode=False), bad=True),
    'read error': dict(card=dict(bad={77: 99}), bad=True),
    'empty partition': dict(card='empty', bad=True),
    'cut off': dict(uboot=0xC0000, bad=True),
    'reset not acknowledged': dict(stuck=1),
}


class Late(Card):
    """Answers the second start only."""
    starts = 0

    def command(self, idx, arg):
        if arg == START:
            self.starts += 1
            self.boot_mode = self.starts > 1
        return super().command(idx, arg)


def load(job):
    family, image, store, strap, what = job
    k = dict(CASES[what])
    bad, how, stuck = k.pop('bad', False), k.pop('card', {}), k.pop('stuck', 0)
    data, u = stage(4 << 20, **k)
    user = bytes(1 << 20)
    card = None if how is None else Late(user, 'mmc', data) if how == 'late' else \
        Card(user, 'mmc', b'\xff' * len(data)) if how == 'empty' else \
        Card(user, 'mmc', data, **how)
    x = ours(image, store, VENDOR[family][2], fresh(family, 0, strap, 0), strap, card,
             stuck=stuck)
    r = x.result
    got = bytes(x.u.mem_read(FILE, len(u)))
    if bad:
        ok = x.err == 'back' and (r[0] or r[1] < 0 or r[2]) and x.us < 10e6
    else:
        ok = x.err == 'back' and not any(r[:3]) and got == u and not card.faults and \
            card.log[-1] == ('C', 0, 0) and not any(e[1] == 'E' for e in x.log)
    return family, strap, what, ok, (x.err, r, x.us, x.uart.decode('latin1'))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    p.add_argument('vendor')
    p.add_argument('family', nargs='*')
    p.add_argument('--cross', default='arm-linux-gnueabihf-')
    p.add_argument('-j', type=int, default=8)
    p.add_argument('-v', action='store_true')
    a = p.parse_args()
    every = a.family or list(VENDOR)
    with tempfile.TemporaryDirectory() as out, ProcessPoolExecutor(a.j) as pool:
        built = {f: build(f, out, a.cross, store='emmc_store') for f in every}
        jobs = [(a.vendor, f, *built[f], seed, strap, corner) for f in every
                for strap in VENDOR[f][3] for seed in range(4)
                for corner in ((0, VENDOR[f][4]) if VENDOR[f][4] else (0,))]
        bad = events = 0
        for what, v, o, ve, oe in pool.map(compare, jobs):
            d = differ(v, o)
            events += len(v)
            if d or (ve, oe) != ('read', 'read') or a.v:
                bad += bool(d or (ve, oe) != ('read', 'read'))
                print(what, 'vendor %s, ours %s, %d events' % (ve, oe, len(v)))
                if d:
                    print('  event %d\n    vendor %s\n    ours   %s' % d)
        print('%d runs against the vendor, %d events: %d differ' % (len(jobs), events, bad))
        jobs = [(f, *built[f], strap, w) for f in every for strap in VENDOR[f][3]
                for w in (CASES if f == every[0] else
                          ('plain', 'TF-A before U-Boot', 'reset not acknowledged'))]
        lost = 0
        for f, strap, w, ok, info in pool.map(load, jobs):
            if not ok or a.v:
                print(f, '%x' % strap, w, ok, info)
            lost += not ok
        print('%d loads and faults: %d failed' % (len(jobs), lost))
    sys.exit(bool(bad or lost))


if __name__ == '__main__':
    main()

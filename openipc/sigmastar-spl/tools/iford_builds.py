#!/usr/bin/env python3
"""Compare openipl's iford hardware set-up with the vendor builds: ordered writes and delays.

iford_builds.py VENDOR-DIR [--resume BCB [--nor IMAGE]] [--out DIR] [--runs N] [--only TEXT]
                [--jobs N] [--limit N] [-v]

From the first instruction to the interrupt controller, without the flash controller's registers
(openipl brings up the flash later). Fuses, reset values, DRAM sizes, data eyes and test
results are random. With --resume both wake a suspended Linux up, to the monitor's first
instruction. LPDDR4X has its resume list in a block after the vendor's IPL: BCB is that block, IMAGE
a NOR image whose chip records the vendor's flash code needs.
"""
import argparse
import os
import random
import struct
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R3,  # noqa: E402
                               UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7, UC_ARM_REG_R8,
                               UC_ARM_REG_R11, UC_ARM_REG_R12, UC_ARM_REG_SP)
import ifado_bootcheck as bootcheck  # noqa: E402
from compare import name, symbols  # noqa: E402
from emu import IMI, reg  # noqa: E402
from profiles import iford as p  # noqa: E402

BGA_NTC = [0x10, 0x11, 0x14, 0x15, 0x30, 0x31, 0x50, 0x51, 0x54, 0x55]
BGA_WB = [0x18, 0x19, 0x1C, 0x1D, 0x34, 0x35, 0x58, 0x59, 0x5C, 0x5D]
QFN = [0x00, 0x05, 0x01, 0x04]
BUILDS = {
    'ddr3-bga': ('ipl-2e28526e', 'ssc029b', '', BGA_NTC + BGA_WB, (32, 64, 128, 256, 512)),
    'ddr3-qfn-1333': ('ipl-43e90d65', 'ssc029c', '', QFN, (64, 128, 256)),
    'ddr3-qfn-2133': ('ipl-346f5f8e', 'ssc029c', 'QFN128_2133=1', QFN, (64, 128, 256)),
    'ddr3-aov-1333': ('ipl-8e7216d1', 'ssc029c', 'AOV=1 BIST=0', QFN, (64, 128, 256)),
    'ddr3-aov-2133': ('ipl-0a330e08', 'ssc029c', 'QFN128_2133=1 AOV=1 BIST=0', QFN, (64, 128, 256)),
    'ddr4': ('ipl-b222a272', 'ssc029a', '', [0x20, 0x00], (128, 256, 512)),
    'lp4x': ('ipl-67a147c3', 'iford-lpddr4x', '', [0x20, 0x00], (128, 256, 512)),
}
LP4_RESUME = 'ipl-32c18fb0'
MARK = struct.pack('<8I', 0x5F474953, 0x00525453, 0x21000000, 0, 0, 1, 0x5A5A55AA, 0)
AWAKE = {reg(0x0034, 0x42): 0xCBA1, reg(0x0030, 0x02): 0}
MONITOR = 0x20000400
KINDS = {'ddr4': ('ddr4',), 'lp4x': ('lp',)}
DELAY_HEAD = bytes.fromhex('30b5bff36f8f53ec0e2f')
FLASH_FIRST = reg(0x100C, 0x48)
# the vendor's image is the one for SD cards
FLASH_CLOCKS = {(0x1007, 0x1A), (0x1007, 0x34), (0x1015, 0x2C), (0x100C, 0x48)}
SKIP_BANKS = {0x100D, 0x100E, 0x1002, 0x1004, 0x1108}
# the vendor leaves the write reference training mode of DDR4 with the wrong bit
PATCH = {'ddr4': (bytes.fromhex('24f00800'), bytes.fromhex('24f08000'))}
STATUS = {
    (0x000E, 0x2E), (0x1022, 0x10), (0x1121, 0x37), (0x1121, 0x38), (0x1613, 0x15),
    (0x1647, 0x33), (0x1648, 0x61), (0x0038, 0x70), (0x101E, 0x48), (0x101E, 0x53),
    (0x0030, 0x02), (0x0034, 0x42), (0x0006, 0x01), (0x1012, 0x00),
}
# one of the vendor's resume lists leaves out a write of the value that is there already
POWER = (0x1012, 0x00)
LOADING = reg(0x003F, 0x60)
STATUS_BANKS = {0x100D, 0x100E, 0x1002, 0x1004, 0x1108, 0x1668, 0x1669, 0x166B, 0x1020, 0x1122}


def steps(d):
    """The DRAM steps: pairs of a name and a function."""
    def text(v):
        o = v - IMI
        e = d.find(b'\0', o) if 0 <= o < len(d) else -1
        t = d[o:e] if e > o else b''
        return t.decode() if 2 < len(t) < 9 and t.isalpha() else ''

    found = {}
    for o in range(0, len(d) - 7, 4):
        a, b = struct.unpack_from('<II', d, o)
        if b & 1 and IMI <= b < IMI + len(d) and text(a):
            found[b - 1] = text(a)
    return found


DATA_CODE = 0xA001020C
PHASE_CTRL = reg(0x1648, 0x54)


def half(u, a):
    return int.from_bytes(u.mem_read(a, 2), 'little')


def taps(phase, k):
    return phase - 0x80 + (k >> 1) if phase & 0x80 else phase


def shift_low(soc, u, get):
    u.reg_write(UC_ARM_REG_R3, half(u, get(UC_ARM_REG_SP) + 72 + 2 * get(UC_ARM_REG_R7)))


def shift_high(soc, u, get):
    u.reg_write(UC_ARM_REG_R3, half(u, get(UC_ARM_REG_SP) + 106 + 2 * get(UC_ARM_REG_R8)))


def mask_low(soc, u, get):
    u.reg_write(UC_ARM_REG_R11, half(u, DATA_CODE))
    u.mem_write(get(UC_ARM_REG_SP) + 48, b'\xff' * 8)


def mask_bits(soc, u, get):
    k = get(UC_ARM_REG_R11)
    u.reg_write(UC_ARM_REG_R12, k * get(UC_ARM_REG_R0) + taps(get(UC_ARM_REG_R5), k))


def mask_itself(soc, u, get):
    u.reg_write(UC_ARM_REG_R1, taps(get(UC_ARM_REG_R1), get(UC_ARM_REG_R11)))


def release(soc, u, _get):
    if soc.peek(PHASE_CTRL) & 2:
        soc.log.append(('W', 2, PHASE_CTRL, soc.peek(PHASE_CTRL) & ~2))
        soc.poke(PHASE_CTRL, soc.peek(PHASE_CTRL) & ~2)


def lp4_shift_low(soc, u, get):
    u.reg_write(UC_ARM_REG_R3, half(u, get(UC_ARM_REG_SP) + 0x50 + 2 * get(UC_ARM_REG_R6)))


def lp4_shift_high(soc, u, get):
    u.reg_write(UC_ARM_REG_R3, half(u, get(UC_ARM_REG_SP) + 0x72 + 2 * get(UC_ARM_REG_R8)))


def bcb_shift_low(soc, u, get):
    u.reg_write(UC_ARM_REG_R3, half(u, get(UC_ARM_REG_SP) + 0x48 + 2 * get(UC_ARM_REG_R6)))


def bcb_shift_high(soc, u, get):
    u.reg_write(UC_ARM_REG_R3, half(u, get(UC_ARM_REG_SP) + 0x6A + 2 * get(UC_ARM_REG_R7)))


def early_bit(soc, u, get):
    a = get(UC_ARM_REG_SP) + 0x10
    u.mem_write(a, (half(u, a) + 1).to_bytes(2, 'little'))


def range_left(soc, u, get):
    soc.left = True


def range_put(soc, u, get):
    if getattr(soc, 'left', False):
        u.reg_write(UC_ARM_REG_R1, 0)
    soc.left = False


# Bugs of the vendor's training that openipl does not have, put right while it runs:
# code to look for, where in it to step in, what to do there.
FIXES = {'ddr4': (
    # a shift of the write data gives all bits the phase of one
    ('bdf848307f2b84bf5b189bb214fb0030', 4, shift_low),
    ('bdf84a3009f108097f2b84bf5b189bb2', 4, shift_high),
    # the lowest bit of lanes 1 to 3 starts at 0, so masks below it are not found, and the
    # late bit counts as many taps as the clock's delay line has in a step, not the data's
    ('1ffa85fb4ff0900909fb01f84fea410a', 4, mask_low),
    # phases from 0x80 up are compared as they are, not in taps
    ('34ab03eb44031bfb005c620033f8a04c1ffa8cfc', 16, mask_bits),
    ('1bfb001034f80a1083b299420bd2069314ab4846195bfcf7', 0, mask_itself),
    # phases that do not fit leave the PHY's update on hold
    ('4ca8fef731facbe0', 6, release),
), 'lp4x': (
    # a shift of the write data gives all bits the phase of one
    ('bdf850307f2b84bf5b189bb214fb0030', 4, lp4_shift_low),
    ('bdf8523009f108097f2b84bf5b189bb2', 4, lp4_shift_high),
    # a command bit that loses its late step loses the common one too
    ('012a01d13880b5e70246', 4, early_bit),
    # the reference voltage keeps its upper range when it leaves that downwards
    ('1e33402122f07f0201f040010a4303f0', 0, range_left),
    ('1e33402122f07f0201f040010a4303f0', 4, range_put),
)}


FIXES['lp4x, resume'] = (
    ('bdf848307f2b84bf5b189bb214fb0030', 4, bcb_shift_low),
    ('bdf84a3008f108087f2b84bf5b189bb2', 4, bcb_shift_high),
) + FIXES['lp4x'][2:]


def fixes(build, image, resume):
    if build == 'lp4x' and resume:
        build += ', resume'
    out = {}
    for code, at, what in FIXES.get(build, ()):
        code = bytes.fromhex(code)
        assert image.count(code) == 1
        out[IMI + image.index(code) + at] = what
    return out


class Soc(p.Soc):
    def __init__(self, image, fixes=None, resume=False, **kw):
        self.fixes, self.resume = fixes or {}, resume
        super().__init__(image, **kw)
        if resume:
            self.u.mem_write(p.DRAM, MARK)

    def step(self, a):
        if a in self.fixes:
            self.fixes[a](self, self.u, self.u.reg_read)
        super().step(a)

    def gic(self, *_):
        if not self.resume:
            self.done('GIC')


def place(x):
    o = x[2] - 0x1F000000
    return o >> 9, (o & 0x1FF) >> 2


def is_reset_slip(x):
    """The vendor writes the old reference voltage to the mode registers' control register."""
    return x[0] == 'W' and place(x) == (0x1613, 0x10) and not x[3] & 0x8000


def clean(log):
    """Writes and delays, but none of the flash controller: the vendor uses it earlier."""
    out, flash = [], False
    for x in log:
        if x[0] == 'L':
            flash = False
        elif x[0] == 'D' and not flash or x[0] == 'W' and x[2] >> 24 == 0x1F and \
                place(x)[0] not in SKIP_BANKS and not is_reset_slip(x):
            out.append(x)
            flash = flash or x[2] == FLASH_FIRST
    return out


def effects(ev, regs):
    """Without the writes that change nothing in the DRAM PHY's phase and delay registers."""
    now, out = {reg(*POWER): 0}, []
    for x in ev:
        if x[0] == 'W' and x[1] == 2 and (place(x)[0] in (0x1648, 0x1649) or place(x) == POWER):
            if now.get(x[2]) == x[3]:
                continue
            now[x[2]] = x[3]
        out.append(x)
    return out


def boot(image, sym, labels, delay, kw):
    kw = dict(kw)
    dram = kw.pop('eye')
    limit = kw.pop('count')
    model = p.Lpddr4x if 'lp' in dram else p.Ddr4 if 'ddr4' in dram else p.Dram
    s = Soc(image, dram=model(*dram[:3]), delay=delay, **kw)
    stops = {sym['ddr_done']: 'GIC'} if sym else {}
    if s.resume:
        stops = {MONITOR: 'GIC'}
    return s.boot(entry=sym.get('entry', p.ENTRY), marks=labels, limit=limit, stops=stops)


def lp4_resume(folder, bcb, nor):
    """The vendor build that has a resume list, and the flash it reads that from."""
    image = open('%s/%s.bin' % (folder, LP4_RESUME), 'rb').read()
    whole = image + open(bcb, 'rb').read()[:0xB00]
    other = open(nor, 'rb').read()
    room, moved = 0xF000, 0x1000
    whole = whole.ljust(room, b'\xff') + other[0xE000:0x18000] + other[0x18000 + moved:]

    def longer(recs):
        for x in recs:
            at, size = struct.unpack_from('<II', x, 20)
            if bytes(x[:4]) == b'IPL\0':
                struct.pack_into('<II', x, 20, 0, room)
            elif at and at < 0x1F000:
                struct.pack_into('<II', x, 20, at + moved, size)
        return recs
    bootcheck.PNI = 0x10000
    return image, bytes(bootcheck.parts(whole, longer))


def one(job):
    build, vendor, flash, ours, sym, labels, delay, bond, seed, kw = job
    v = boot(vendor, {}, labels, {delay: 2}, dict(kw, nor=p.chip(flash),
                                                    fixes=fixes(build, vendor, kw.get('resume'))))
    o = boot(ours, sym, {sym['ddr_init']: 'early'}, {sym['delay_ticks']: 1}, kw)
    ev, eo = clean(v.log), clean(o.log)
    if 'aov' in build and v.err == 'halt':     # goes on to a second system, which is not there
        v.err = 'GIC'
        ev = ev[:max(i for i, x in enumerate(ev) if x[0] == 'W' and x[2] == LOADING)]
    if build == 'lp4x' and not kw.get('resume'):
        eo = [x for x in eo if x[0] != 'W' or place(x) not in FLASH_CLOCKS]
    elif build == 'lp4x':    # reads its list from the flash, so sets the flash clock first
        ev = [('W', 2) + x[2:] if x[:2] == ('W', 4) else x for x in ev
              if x[0] != 'W' or place(x) not in ((0x1038, 0x32), (0x1015, 0x2A))]
    # leaving the vendor's flash code changes nothing here, the marker comes with 'early'
    kind = 'same'
    if v.err != 'GIC' and kw['bist'][:2] == ['fail', 'fail']:
        return build, bond, seed, len(ev), 'odd end: ' + v.err, v.uart[-80:]
    if kw['bist'][:2] == ['fail', 'fail']:
        n = next((i for i, x in enumerate(ev) if x[0] == 'W' and x[2] == reg(0x000E, 0x2E)), -1)
        ev, kind = ev[:n + 1], 'dead'
        if o.err != 'halt':
            return build, bond, seed, len(ev), 'no halt: ' + o.err, o.uart[-80:]
    elif not v.err == o.err == 'GIC':
        return build, bond, seed, len(ev), 'ended %s and %s' % (v.err, o.err), \
            v.uart[-120:] + b' / ' + o.uart[-120:]
    if ev != eo:
        ev, eo = effects(ev, None), effects(eo, None)
        kind = 'effect' if kind == 'same' else kind
    if ev == eo:
        return build, bond, seed, len(ev), kind, ''
    bad = next((i for i, (a, b) in enumerate(zip(ev, eo)) if a != b), min(len(ev), len(eo)))
    cut = slice(max(0, bad - 3), bad + 4)
    return build, bond, seed, len(ev), 'at %u of %u and %u' % (bad, len(ev), len(eo)), \
        '\n  vendor: %s\n  ours:   %s\n  %s' % (' | '.join(map(name, ev[cut])),
                                                 ' | '.join(map(name, eo[cut])), v.uart[-200:])


def scenario(r, seed, rmw, sizes):
    efuse = {reg(0x1023, n): r.getrandbits(16) if seed else 0 for n in range(0x40, 0x54)}
    regs = {a: r.getrandbits(16) for a in rmw} if seed > 1 else {}
    if seed > 1:
        regs[reg(0x101F, 0x70)] = r.getrandbits(16) & ~0x300 | r.choice([0, 0x300])
        if r.random() < .5:
            regs[reg(0x0031, 0x03)] = 0
    bist = [['ok'], ['ok'], ['ok'], ['fail', 'ok'], ['fail', 'fail']][r.randrange(5) if seed > 2 else 0]
    noise = r.choice([0, 0, 0, 0, .1, .5]) if seed > 2 else 0
    out = dict(dram_mb=r.choice(sizes), efuse=efuse, regs=regs, bist=bist,
               eye=(seed, noise, r.random() < .7))
    if seed > 1 and seed % 2:   # the DRAM's reference voltages near the edges of a range
        for n in (0x30, 0x31):
            regs[reg(0x1011, n)] = r.choice([0, 0x40]) | r.choice([*range(6), *range(0x2C, 0x34)])
    return out


def main():
    a = argparse.ArgumentParser()
    a.add_argument('vendor')
    a.add_argument('--out', default='build/iford-builds')
    a.add_argument('--runs', type=int, default=6)
    a.add_argument('--seed', type=int, default=0)
    a.add_argument('--only', default='')
    a.add_argument('--jobs', type=int, default=4)
    a.add_argument('--limit', type=int, default=80_000_000)
    a.add_argument('--resume', metavar='BCB')
    a.add_argument('--nor')
    a.add_argument('-v', action='store_true')
    a = a.parse_args()
    failed = 0
    for build, (image, soc, options, bonds, sizes) in BUILDS.items():
        if a.only not in build or a.resume and 'AOV' in options:
            continue
        vendor = open('%s/%s.bin' % (a.vendor, image), 'rb').read()
        if build in PATCH:
            assert vendor.count(PATCH[build][0]) == 1
            vendor = vendor.replace(*PATCH[build])
        flash = vendor
        if a.resume:
            if build == 'lp4x':
                vendor, flash = lp4_resume(a.vendor, a.resume, a.nor)
            image += ', resume'
            options = (options + ' RESUME=1').strip()
        delay, labels = IMI + vendor.index(DELAY_HEAD), steps(vendor)
        out = '%s/%s%s' % (a.out, build, '-resume' if a.resume else '')
        subprocess.run(['make', '--no-print-directory', 'SOC=' + soc, 'OUT=' + out,
                        'CONFIG=' + options], check=True, stdout=subprocess.DEVNULL)
        ours, sym = open(out + '/ipl.bin', 'rb').read(), symbols(out + '/ipl.elf')
        s = boot(vendor, {}, labels, {delay: 2}, dict(
            eye=(0, 0, True) + KINDS.get(build, ()), count=a.limit, nor=p.chip(flash), bond=bonds[0],
            resume=bool(a.resume), regs=AWAKE if a.resume else {}, dram_mb=sizes[-1],
            efuse={reg(0x1023, n): 0xFFFF for n in range(0x40, 0x54)}))
        rmw = sorted({x[2] & ~3 for x in s.log if x[0] == 'R'})
        rmw = [x for x in rmw if place((0, 0, x)) not in STATUS and
               place((0, 0, x))[0] not in STATUS_BANKS]
        if a.resume and build == 'lp4x':    # the list writes whole bytes, the code sets bits
            rmw = [x for x in rmw if place((0, 0, x))[0] != 0x1614]
        jobs = []
        for b in bonds:
            for seed in range(a.seed, a.seed + a.runs):
                r = random.Random('%s %u %u' % (build, b, seed))
                kw = dict(scenario(r, seed, rmw, sizes), bond=b, count=a.limit)
                kw['eye'] += KINDS.get(build, ())
                if 'BIST=0' in options:
                    kw['bist'] = ['ok']
                if a.resume:
                    kw.update(resume=True, bist=['ok'], regs={**kw['regs'], **AWAKE})
                jobs.append((build, vendor, flash, ours, sym, labels, delay, b, seed, kw))
        count, total, bad = {}, 0, 0
        with ProcessPoolExecutor(a.jobs) as ex:
            for _, bond, seed, n, why, more in ex.map(one, jobs):
                total += n
                count[why] = count.get(why, 0) + (why in ('same', 'effect', 'dead'))
                if count[why]:
                    continue
                bad += 1
                if bad <= (50 if a.v else 2):
                    print('%s package %02x seed %u: %s %s' % (build, bond, seed, why, more))
        print('%s (%s): %u packages, %u runs, %u events, %u registers randomised: %u the same, '
              '%u but for writes that change nothing, %u dead DRAM, %u mismatches' % (
                  build, image, len(bonds), len(jobs), total, len(rmw), count.get('same', 0),
                  count.get('effect', 0), count.get('dead', 0), bad), flush=True)
        failed += bad
    sys.exit(bool(failed))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Compare openipl's infinity6c options with the vendor builds that have them.

infinity6c_builds.py VENDOR-DIR [--out DIR] [--runs N] [--stress N] [--only TEXT] [-v]

VENDOR-DIR holds the vendor's ipl-*.bin; what each was built with is read from it.
"""
import argparse
import collections
import glob
import os
import random
import re
import struct
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from unicorn import UC_HOOK_MEM_WRITE  # noqa: E402
from unicorn.arm_const import (UC_ARM_REG_C1_C0_2, UC_ARM_REG_CPSR,  # noqa: E402
                               UC_ARM_REG_FPEXC, UC_ARM_REG_PC)
from compare import events, name, symbols  # noqa: E402
from emu import IMI, RIU  # noqa: E402
from profiles import infinity6c as p  # noqa: E402

REVISIONS = {b'g53bc6fb': 0, b'g3024a1a': 0, b'g2472466': 1, b'gfe26698': 2, b'g29c2312': 3}
NEW_PACKAGES = sorted(p.PACKAGES + [0x29, 0x2D])
FSP = range(RIU + 0x2C00, RIU + 0x3000)
VARIANT = 0x1F203FC0
HIGH = 0x40000000
PAGE_END = IMI + 0x1000
IT_BITS = 0x0600FC00
# what a loader without BootROM service does to its flash before the first command
FLASH_SETUP = {0x1F200808, 0x1F203D40, 0x1F002FE8}
# mode registers are sent with halfword or byte writes of the same value
MODE_CTRL = 0x1F202400
JOBS = 8


def in_it_block(d, at):
    for o in range(at - 2, at - 18, -2):
        v = struct.unpack_from('<H', d, o)[0]
        if v & 0xFF00 != 0xBF00 or not v & 0xF:
            continue
        o += 2
        for _ in range(4 - (v & -v & 0xF).bit_length() + 1):
            if o == at:
                return True
            o += 4 if struct.unpack_from('<H', d, o)[0] >> 11 >= 0x1D else 2
    return False


class Soc(p.Soc):
    """Ends at the flash, and has the second half of a 1 GiB DRAM."""

    def __init__(self, image, rtc=0, bist_fails=0, **kw):
        self.rtc, self.bist_fails = rtc, bist_fails
        self.free_page_end = not in_it_block(image, PAGE_END - IMI)
        super().__init__(image, **kw)

    def on_read(self, a, size):
        if a == p.RTC_TRIM + 4 and self.rtc:
            self.rtc -= 1
            self.poke(a, self.peek(a) ^ 1)
            self.after(a, self.peek(a) ^ 1)
        super().on_read(a, size)

    def run(self, sp=None, entry=IMI):
        """Unicorn 2.1 carries an IT block over a page end into the next instruction."""
        start = self.u.emu_start

        def split(at, _until, count=0):
            start(at, PAGE_END if self.free_page_end else 0xFFFFFFFE, count=count)
            if self.err or self.u.reg_read(UC_ARM_REG_PC) & ~1 != PAGE_END:
                return
            self.u.reg_write(UC_ARM_REG_CPSR, self.u.reg_read(UC_ARM_REG_CPSR) & ~IT_BITS)
            start(PAGE_END | 1, 0xFFFFFFFE, count=count)
        self.u.emu_start = split
        return super().run(sp, entry)

    def setup(self):
        super().setup()
        self.u.mem_map(HIGH, 0x20000000)
        self.u.hook_add(UC_HOOK_MEM_WRITE, self.dram_wr, begin=HIGH, end=HIGH + 0x1FFFFFFF)

    def dram_wr(self, u, t, a, size, v, d):
        if self.dram_mb < 1024:
            super().dram_wr(u, t, a, size, v, d)

    def bist(self, v):
        super().bist(v)
        if not v & 0x80 and self.bist_fails:
            self.bist_fails -= 1
            self.after(p.BIST, v | 0xA000)

    def wr(self, u, t, a, size, v, d):
        super().wr(u, t, a, size, v, d)
        if a in FSP:
            self.done('FSP')


def delays_of(d):
    at = [x.start() for x in re.finditer(rb'\x70\xb5\x00\x22.\x4d\x01\x46', d, re.S)]
    if at:
        return {IMI + x: 1 for x in at}
    return {IMI + x.start(): 2 for x in re.finditer(
        rb'[\x30\x70\xf0-\xf8]\xb5(..){0,2}\xbf\xf3\x6f\x8f.{4,12}\xbf\xf3\x6f\x8f', d, re.S)}


def entry_of(d):
    for o in range(0xA4, 0x200, 4):
        if struct.unpack_from('<I', d, o)[0] >> 25 == 0x7D:
            return IMI + o
    raise SystemExit('no way into the C code found')


def config(d):
    rev = next(v for k, v in REVISIONS.items() if k in d)
    c = {'HW_REV': rev}

    def has(s):
        return s in d

    m = re.search(rb'MCPMEM=(\d+)', d)
    if m:
        c['DDR_RATE'] = int(m[1])
    if has(b'DDR_SPAN_EN=1'):
        c['DDR_SPREAD'] = 1
    if has(b'CA7_JTAG_EN=0'):
        c['CPU_JTAG'] = 0
    if has(b'VOLTAGE=IDAC'):
        c['CORE_IDAC'] = 1
    if has(b'FBPL=1') or has(b'TTFF'):
        c['FAST_INIT'] = 1
    if has(b'MEMAUTOK=0'):
        c['DDR_TRAINING'] = 0
    return ' '.join('%s=%d' % x for x in c.items())


def tidy(log):
    out, high = [], 0
    for x in log:
        if x[0] == 'W' and x[2] == MODE_CTRL + 2:
            continue
        if x[0] == 'W' and x[2] == MODE_CTRL and x[1] == 1:
            x = ('W', 2) + x[2:3] + (x[3] | high << 8,)
        if x[0] == 'W' and x[2] == MODE_CTRL + 1:
            high = x[3]
        elif x[0] == 'W' and x[2] == MODE_CTRL:
            high = x[3] >> 8
        if x[0] == 'D' and out and out[-1][0] == 'D':
            x = ('D', 0, 0, x[3] + out.pop()[3])
        out.append(x)
    return out


def scenario(package, seed, rmw, rev):
    kw = p.scenario(package, seed, rmw)
    if seed and seed % 4 == 0 and rev:
        kw['dram_mb'] = 1024
    # the memory test fails: once, or for good, where openipl halts and the vendor goes on
    if rev and seed % 4 > 1:
        kw['bist_fails'] = seed % 4 - 1
    # after a timeout revisions 0 and 1 retry with a wrapped counter, openipl gives up
    if seed and seed % 3 == 0 and rev >= 2:
        kw['efuse'][0x42] |= 0x40
        kw['rtc'] = random.Random(package * 64 + seed).randrange(1, 60)
    return kw


def one(job):
    path, build, package, seed, rmw, rev, stress = job
    d = open(path, 'rb').read()
    kw = p.stress_scenario(seed) if stress else scenario(package, seed, rmw, rev)
    gives_up = kw.get('bist_fails') == 2 and b'BIST0_' in d
    v = Soc(d, bond=package, delay=delays_of(d), skip_delays=True, **kw)
    v.u.reg_write(UC_ARM_REG_C1_C0_2, 0xF00000)
    v.u.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
    v.run(p.STACK, entry_of(d))
    sym = symbols(build + '/ipl.elf')
    o = Soc(open(build + '/ipl.bin', 'rb').read(), bond=package, delay=sym['delay_ticks'],
            stop=sym['halt' if gives_up else 'ddr_done'], skip_delays=True, **kw).run(p.STACK, sym['entry'])
    ev, eo = tidy(events(v)), tidy(events(o))
    while v.err == 'FSP' and len(ev) > len(eo) and ev[-1][0] == 'W' and \
            (ev[-1][2] in FLASH_SETUP or ev[-1][2] in FSP):
        ev.pop()
    if gives_up:
        ev = ev[:len(eo)]
    if stress and ev != eo and p.tolerated(ev, eo, v.uart.decode('latin1')):
        eo = ev
    bad = next((i for i, (a, b) in enumerate(zip(ev, eo)) if a != b),
               None if len(ev) == len(eo) else min(len(ev), len(eo)))
    if v.err not in ('GIC', 'FSP') or o.err != 'stop':
        bad = bad or 0
    i = bad or 0
    return (os.path.basename(path), package, seed, v.dram_mb, len(ev), len(eo), bad, v.err,
            o.err, [name(x) for x in ev[max(0, i - 3):i + 4]],
            [name(x) for x in eo[max(0, i - 3):i + 4]])


def compile_all(configs, out):
    dirs = {}
    for c in configs:
        dirs[c] = '%s/%s' % (out, re.sub(r'\W+', '-', c.lower()))

    def make(c):
        return subprocess.Popen(['make', '-s', 'SOC=infinity6c', 'OUT=' + dirs[c],
                                 'CONFIG=' + c], stdout=subprocess.DEVNULL)
    todo = list(configs)
    while todo:
        for c, q in [(c, make(c)) for c in todo[:JOBS]]:
            if q.wait():
                raise SystemExit('CONFIG="%s" does not build' % c)
        todo = todo[JOBS:]
    return dirs


def probe(path):
    d = open(path, 'rb').read()
    rmw = set()
    for package in p.PROBE_PACKAGES:
        s = Soc(d, bond=package, delay=delays_of(d), skip_delays=True, **p.probe())
        s.u.reg_write(UC_ARM_REG_C1_C0_2, 0xF00000)
        s.u.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
        s.run(p.STACK, entry_of(d))
        rmw |= {x[2] & ~3 for x in s.log if x[0] == 'R'}
    return {x for x in rmw if p.randomise(x) and x != VARIANT and x not in FSP}


def main():
    a = argparse.ArgumentParser()
    a.add_argument('vendor')
    a.add_argument('--out', default='build/infinity6c-builds')
    a.add_argument('--runs', type=int, default=4)
    a.add_argument('--stress', type=int, default=20)
    a.add_argument('--only', default='')
    a.add_argument('-v', action='store_true')
    a = a.parse_args()
    paths = sorted(glob.glob(a.vendor + '/ipl-*.bin'))
    conf = {x: config(open(x, 'rb').read()) for x in paths}
    paths = [x for x in paths if a.only in conf[x] + os.path.basename(x)]
    if not paths:
        raise SystemExit('nothing to compare')
    dirs = compile_all(sorted({conf[x] for x in paths}), a.out)
    total = collections.Counter()
    bad = collections.Counter()
    rand = {}
    shown = 0
    with ProcessPoolExecutor(max_workers=JOBS) as ex:
        rmw = dict(zip(paths, ex.map(probe, paths)))
        jobs = []
        for x in paths:
            rev = int(re.search(r'HW_REV=(\d)', conf[x])[1])
            for package in (NEW_PACKAGES if rev else p.PACKAGES):
                jobs += [(x, dirs[conf[x]], package, s, rmw[x], rev, False)
                         for s in range(a.runs)]
            if 'DDR_TRAINING=0' not in conf[x] and conf[x] not in rand:
                jobs += [(x, dirs[conf[x]], p.PACKAGES[s % len(p.PACKAGES)], s, None, rev, True)
                         for s in range(a.stress)]
            rand[conf[x]] = len(rmw[x])
        for job, r in zip(jobs, ex.map(one, jobs, chunksize=4)):
            c = conf[job[0]]
            total[c, 'runs'] += 1
            total[c, 'events'] += r[4]
            if r[6] is None:
                continue
            bad[c] += 1
            shown += 1
            if shown <= (50 if a.v else 4):
                print('%s package %02x seed %u, %u MiB: %u vs %u events, first difference at'
                      ' %s (vendor ended %s, ours %s)' % r[:9])
                print('  vendor:', ' | '.join(r[9]))
                print('  ours:  ', ' | '.join(r[10]))
    for c in sorted({conf[x] for x in paths}):
        print('%-60s %2u images, %4u runs, %8u events, %3u registers randomised: %u differ' %
              (c, sum(conf[x] == c for x in paths), total[c, 'runs'], total[c, 'events'],
               rand[c], bad[c]))
    print('%u images, %u mismatches' % (len(paths), sum(bad.values())))
    sys.exit(bool(sum(bad.values())))


if __name__ == '__main__':
    main()

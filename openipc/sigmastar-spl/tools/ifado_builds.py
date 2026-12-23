#!/usr/bin/env python3
"""Compare openipl's ifado options with all the vendor builds, block by block.

ifado_builds.py VENDOR-DIR [--out DIR] [--runs N] [--only TEXT] [-v]

The vendor loaders run a table of named steps whose order differs between builds. Each step's
register writes and delays are cut out, put in the order of the newest build and compared
with openipl built with the matching options.
"""
import argparse
import os
import random
import struct
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare import events, name, symbols  # noqa: E402
from emu import IMI, reg  # noqa: E402
from profiles import ifado as p  # noqa: E402

QFN88 = [0x10, 0x11, 0x14, 0x15, 0x18, 0x19]
ALL = [0x00, 0x04] + QFN88 + [0x21, 0x23, 0x25, 0x29]
ORDER = ['start', 'retelling_part_name_tag', 'plat_all_clk_early_init', 'ipl_fsp_qspi_init',
         'rtc_clk_init', 'drv_uart_init', 'drv_gpio_section_config', 'early', 'ddr', 'misc',
         'trim', 'pll', 'size', 'bist', 'arbiter', 'hw_watchdog_init', 'drv_bach_init',
         'plat_ipl_plat_init', 'check_set_disabled_func', 'drv_emac_section_config']
BUILDS = {
    'ipl-b3aba10d': (0xA0001188, QFN88, ''),
    'ipl-1d3e027b': (0xA0000A48, ALL, 'AUDIO_INIT=1 WATCHDOG=120'),
    'ipl-d37e861a': (0xA0000F46, ALL, 'AUDIO_INIT=1 DDR_SET=1'),
}
PART_REGS = {reg(0x1004, 0x0E), reg(0x1004, 0x0F)}
EMAC = reg(0x1511, 0)
BIST_END = {reg(0x1012, 0x72): 4, reg(0x1012, 0x73): 20}
SPARED = 0x300000
DEAD = ('fail', 'hang')
FAIL_MARK = ('W', 1, reg(0x000E, 0x2E), 0x79)
JOBS = 8


def steps(d):
    """The initcall table is (function, name) pairs, the DRAM one (name, function) pairs."""
    def text(v):
        o = v - IMI
        e = d.find(b'\0', o) if 0 <= o < len(d) else -1
        t = d[o:e] if e > o else b''
        return t.decode() if len(t) > 2 and t.replace(b'_', b'').isalnum() else ''

    found = {}
    for o in range(0, len(d) - 7, 4):
        a, b = struct.unpack_from('<II', d, o)
        if a & 1 and IMI <= a < IMI + len(d) and '_' in text(b):
            found[a - 1] = text(b)
        if b & 1 and IMI <= b < IMI + len(d) and text(a) in ORDER + ['late']:
            found[b - 1] = text(a)
    return found


class Soc(p.Soc):
    def __init__(self, image, labels=None, **kw):
        self.labels = labels or {}
        super().__init__(image, **kw)

    def step(self, a):
        if a in self.labels:
            self.log.append(('L', 0, 0, self.labels[a]))
        super().step(a)


def expected(log, size):
    blocks, now = {}, 'start'
    for x in log:
        if x[0] == 'L':
            now = x[3]
        elif x[0] != 'R':
            blocks.setdefault(now, []).append(x)
    out = [x for k in ORDER for x in blocks.pop(k, [])]
    odd = [k for k in blocks if k not in ('late',)]
    fixed = []
    for x in out[1:]:
        shift = BIST_END.get(x[2]) if x[0] == 'W' else None
        if shift and x[3] == size >> shift & 0xFFFF:
            x = x[:3] + (size - SPARED - 1 >> shift & 0xFFFF,)
        fixed.append(x)
    return fixed, odd


def one(job):
    vendor, ours, sym, delay, package, kw, labels = job
    stop = next(a for a, n in labels.items() if n == 'sstar_spinor_initcall')
    v = Soc(vendor, bond=package, delay={delay: 2}, stop=stop, labels=labels, **kw)
    v.run(p.STACK, IMI + 0x20)
    ev, odd = expected(v.log, {0: 64, 1: 128, 2: 256, 3: 256}[package & 3] << 20)
    o = Soc(ours, bond=package, delay=sym['delay_ticks'], stop=sym['ddr_done'], **kw)
    eo = events(o.run(p.STACK, sym['entry']))
    names = set(labels.values())
    if 'retelling_part_name_tag' not in names:
        eo = [x for x in eo if x[2] not in PART_REGS]
    if v.log and not any(x[0] == 'L' and x[3] == 'drv_emac_section_config' for x in v.log):
        eo = [x for x in eo if x[2] != EMAC]
    if kw.get('bist') == DEAD:
        # openipl stops where the vendor goes on with DRAM that does not work
        cut = next((i for i, x in enumerate(ev) if x[2] == FAIL_MARK[2] and x[3] == FAIL_MARK[3]), -1)
        good = eo == ev[:cut + 1] and b'[HALT]' in o.uart and v.err == 'stop'
        return package, len(eo), 'dead' if good else 'second BIST failure: %d of %d, %s' % (
            len(eo), cut, o.err)
    halted = v.err is None and '[HALT]' in v.uart.decode('latin1')
    halted = halted and o.err is None and b'[HALT]' in o.uart
    bad = next((i for i, (a, b) in enumerate(zip(ev, eo)) if a != b), None)
    if bad is None and len(ev) != len(eo):
        bad = min(len(ev), len(eo))
    if bad is None and not odd and (halted or v.err == o.err == 'stop'):
        return package, len(ev), 'halt' if halted else None
    cut = slice(max(0, (bad or 0) - 3), (bad or 0) + 4)
    return package, len(ev), 'at %s, ended %s %s, %s\n  vendor: %s\n  ours:   %s' % (
        bad, v.err, o.err, odd, ' | '.join(map(name, ev[cut])), ' | '.join(map(name, eo[cut])))


def gpio_table(r):
    """A board maker's pad list: output enable, level and up to three more registers a pad."""
    out, pads = b'', r.randint(1, 5)
    for i in range(pads):
        for _ in range(2 + r.randint(0, 3)):
            out += struct.pack('<BBHHH', i + 1, r.randrange(0x80), r.choice([0x103C, 0x003F]),
                               r.getrandbits(16), r.choice([0, r.getrandbits(16)]))
    n = len(out) + 0x20
    head = bytes(16) + struct.pack('<IHH', 0x5F464347, pads, 0) + bytes(8)
    return head + out + bytes(10) + struct.pack('<HI', n, 0x4743465F) + bytes(16)


def with_table(image, r, key):
    body = image + bytes(-len(image) % 16)
    body += gpio_table(r) + bytes(key)
    return body[:8] + struct.pack('<H', len(body)) + body[10:]


def main():
    a = argparse.ArgumentParser()
    a.add_argument('vendor')
    a.add_argument('--out', default='build/ifado-builds')
    a.add_argument('--runs', type=int, default=8)
    a.add_argument('--only', default='')
    a.add_argument('-v', action='store_true')
    a = a.parse_args()
    failed = 0
    for build, (delay, packages, options) in BUILDS.items():
        vendor = open('%s/%s.bin' % (a.vendor, build), 'rb').read()
        labels = steps(vendor)
        rmw = set()
        for b in (0x10, 0x15):
            stop = next(x for x, n in labels.items() if n == 'sstar_spinor_initcall')
            s = p.Soc(vendor, bond=b, delay={delay: 2}, stop=stop, efuse=[0xFFFF] * 0x80)
            rmw |= {x[2] & ~3 for x in s.run(p.STACK, IMI + 0x20).log if x[0] == 'R'}
        rmw = {x for x in rmw if p.randomise(x)}
        for kind in ('plain', 'halt', 'gpio'):
            if kind == 'gpio' and 'drv_gpio_section_config' not in labels.values():
                continue
            if a.only not in '%s-%s' % (build, kind):
                continue
            opt = options + {'plain': '', 'halt': ' DISABLED_HALT=1', 'gpio': ' GPIO_TABLE=1'}[kind]
            out = '%s/%s-%s' % (a.out, build, kind)
            subprocess.run(['make', '--no-print-directory', 'SOC=ifado', 'OUT=' + out,
                            'CONFIG=' + opt.strip()], check=True, stdout=subprocess.DEVNULL)
            ours, sym = open(out + '/ipl.bin', 'rb').read(), symbols(out + '/ipl.elf')
            jobs = []
            for b in packages:
                for seed in range(a.runs):
                    r = random.Random(b << 16 | seed)
                    kw, v, o = p.scenario(b, seed, rmw), vendor, ours
                    if kind == 'halt':
                        regs = kw.setdefault('regs', {})
                        regs.update({p.CORNER + 4 * n: r.choice([0, r.getrandbits(16)])
                                     for n in range(0x19, 0x1E)})
                        if 'retelling_part_name_tag' in labels.values() and '1d3e' not in build:
                            regs[p.CORNER + 4 * 0x70] = r.getrandbits(16)
                    if kind == 'gpio':
                        key = r.choice([0, 0x100, 0x200])
                        kw['corner'] = kw.get('corner', 0) & 0x3FFF | (0xC000 if key == 0x200 else 0)
                        state = r.getstate()
                        v = with_table(vendor, r, key)
                        r.setstate(state)
                        o = with_table(ours, r, key)
                    if kind == 'plain' and seed == a.runs - 1:
                        kw['bist'] = DEAD
                    kw['limit'] = 4_000_000
                    jobs.append((v, o, sym, delay, b, kw, labels))
            total = bad = halts = dead = 0
            with ProcessPoolExecutor(JOBS) as ex:
                for package, n, why in ex.map(one, jobs, chunksize=2):
                    total += n
                    halts += why == 'halt'
                    dead += why == 'dead'
                    if why in (None, 'halt', 'dead'):
                        continue
                    bad += 1
                    if bad <= (50 if a.v else 2):
                        print('%s %s package %02x: %s' % (build, kind, package, why))
            print('%s %s [%s]: %u packages, %u runs, %u events, %u halts on both sides, '
                  '%u failed BIST twice, %u mismatches' % (build, kind, opt.strip(), len(packages), len(jobs), total,
                                     halts, dead, bad))
            failed += bad
    sys.exit(bool(failed))


if __name__ == '__main__':
    main()

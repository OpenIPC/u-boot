#!/usr/bin/env python3
"""Compare openipl's ifliegen options with all the vendor builds, step by step.

ifliegen_builds.py VENDOR-DIR [--out DIR] [--runs N] [--only TEXT] [--jobs N] [-v]

The vendor loaders run a table of named steps. Each step's register writes and delays are cut
out, put in our order and compared with openipl built with the matching options. Known
differences are taken out of one side only where they are as described, and counted:
  rtos pads  the dual-system and lightning builds route the second system's
         UART by package first (103C.60: 0100 on QFN88, 0080 on QFN128)
  urdma  the dual-system build does not use the UART's DMA for its console
  size   the older DDR value set does not write the DRAM size to 1659.0D
  pads   the SD and eMMC builds leave the SPI flash controller alone
  drain  before the suspended kernel, 2 ms for the last of our console to leave the UART
  restart  without a suspended kernel in the DRAM the vendor's stands still, ours resets the chip
"""
import argparse
import glob
import os
import random
import struct
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare import events, name, symbols  # noqa: E402
from emu import IMI, reg  # noqa: E402
from ifado_builds import steps as named_steps  # noqa: E402
from profiles import ifliegen as p  # noqa: E402

QFN88, QFN128 = [0x00, 0x01, 0x04, 0x05], [0x09, 0x0A, 0x0D, 0x0E]
ORDER = ['start', 'plat_all_clk_early_init', 'plat_set_boot_reason', 'rtc_clk_init',
         'plat_set_resume_wdt', 'drv_uart_init', 'ipl_fsp_qspi_init', 'early', 'ddr', 'misc',
         'trim', 'pll', 'resume', 'size', 'bist', 'rtc_pll_init', 'plat_ipl_plat_init',
         'tz_ipl_init_setup', 'check_set_disabled_func', 'ipl_resume_os']
DRAM_STEPS = ('early', 'ddr', 'misc', 'trim', 'pll', 'size', 'bist', 'arbiter', 'late', 'resume')
STOPS = ('sgs_spinor_initcall', 'sgs_spinand_initcall', 'env_initcall',
         'ipl_record_init')
SAME = 'ipl_fsp_qspi_init', 'sgs_fsp_qspi_init'
DELAY = struct.pack('<5H', 0xB530, 0xF3BF, 0x8F6F, 0xEC53, 0x2F0E)
OLD_DDR = 'plat_all_clk_early_init', 'nand_dualos'
UART_PADS = 'W', 2, reg(0x103C, 0x60)
DDR_SIZE = reg(0x1659, 0x0D)
PADS = [reg(0x100E, 0x47), reg(0x100D, 0x03), reg(0x1007, 0x1A), reg(0x1007, 0x34), reg(0x1015, 0x2C),
        reg(0x100C, 0x48), reg(0x100E, 0x0A), reg(0x100E, 0x66), reg(0x100E, 0x67)]
URDMA = [reg(0x1107, n) for n in (0, 0, 0, 0x1A, 0x16, 0x1D)]
EMULATORS = b'ifliegen_fpga', b'ifliegen_pz1'
PADS_AT = 1
REGION_CHECK = b'Region Mismatch'
NO_RESUME = b"don't support resume!"
MODES_AGAIN = bytes.fromhex('42f22e')
DEAD = ('fail', 'fail')
DRAIN = 'D', 0, 0, 24000
FAIL_MARK = ('W', 1, reg(0x000E, 0x2E), 0x79)
POR, WDT_CLEAR, FLASH_RESET = reg(0x0006, 0x01), reg(0x0030, 0x02), reg(0x003F, 0x1D)
MARK_AT = IMI + 0x3E000


def steps(d):
    found = {a: n for a, n in named_steps(d).items() if n not in DRAM_STEPS}
    for o in range(0, len(d) - 7, 4):
        a, b = struct.unpack_from('<II', d, o)
        if b & 1 and IMI <= b < IMI + len(d) and IMI <= a < IMI + len(d):
            e = d.find(b'\0', a - IMI)
            t = d[a - IMI:e].decode('latin1')
            if t in DRAM_STEPS:
                found[b - 1] = t
    return found


class Soc(p.Soc):
    def __init__(self, image, labels=None, **kw):
        self.labels = labels or {}
        self.stops = {a for a, n in self.labels.items() if n in STOPS and not kw.get('stop')}
        super().__init__(image, **kw)

    def wr(self, *x):
        super().wr(*x)
        if self.uart.endswith(b'[HALT]'):
            self.done('halt')

    def gic(self, *_):
        pass

    def step(self, a):
        if a in self.labels:
            self.log.append(('L', 0, 0, self.labels[a]))
        super().step(a)
        if a in self.stops:
            self.done('stop')


def expected(log):
    blocks, now, seen = {}, 'start', set()
    for x in log:
        if x[0] == 'L':
            now = x[3]
            seen.add(now)
        elif x[0] != 'R':
            blocks.setdefault(now, []).append(x)
    # one function under both names, done twice with the same values
    pads = blocks.pop(SAME[1], [])
    half = len(pads) // 2 if SAME[0] in seen else len(pads)
    wrong = half < len(pads) and pads[:half] != pads[half:]
    blocks[SAME[0]] = pads[:half]
    out = [x for k in ORDER for x in blocks.pop(k, [])]
    return out[1:], [SAME[1]] * wrong + list(blocks)


def without(ev, regs):
    """The one run of writes to these registers, taken out."""
    at = [i for i in range(len(ev)) if [x[2] for x in ev[i:i + len(regs)]] == regs]
    return ev[:at[0]] + ev[at[0] + len(regs):] if len(at) == 1 else ev


def restart(ev):
    """Where the reset at the end starts, None if it is not one."""
    for flash in ([], [FLASH_RESET] * 3):
        want = [0, POR, WDT_CLEAR, *flash, 0, FAIL_MARK[2], 0]
        if [x[2] for x in ev[-len(want):]] == want and ev[-len(want)] == DRAIN and ev[-2] == FAIL_MARK:
            return len(ev) - len(want)
    return None


def one(job):
    vendor, ours, sym, package, kw, labels, resume, old = job
    at = vendor.find(DELAY)
    v = Soc(vendor, bond=package, delay={IMI + at: 2}, stop=resume, labels=labels, **kw)
    v.run(p.STACK, p.VENDOR_ENTRY)
    ev, odd = expected(v.log)
    o = Soc(ours, bond=package, delay=sym['delay_ticks'], stop=resume or sym['ddr_done'], **kw)
    eo = events(o.run(p.STACK, sym['entry']))
    known = set()
    gate = [i for i, x in enumerate(ev) if x[:3] == UART_PADS]
    pads = kw['regs'].get(UART_PADS[2], 0) & ~0x180 | (0x100 if package in QFN88 else 0x80)
    if gate == [PADS_AT] and ev[PADS_AT][3] == pads:
        del ev[PADS_AT]
        known.add('rtos pads')
    if old and not any(x[2] == DDR_SIZE for x in ev):
        known |= {'size' for x in eo if x[2] == DDR_SIZE}
        eo = [x for x in eo if x[2] != DDR_SIZE]
    if not any(x[2] in URDMA for x in ev):
        known |= {'urdma'} if len(without(eo, URDMA)) < len(eo) else set()
        eo = without(eo, URDMA)
    if SAME[0] not in labels.values() and SAME[1] not in labels.values():
        known.add('pads')
        eo = without(eo, PADS)
    if resume and eo[-1:] == [DRAIN]:
        known.add('drain')
        del eo[-1]
    if kw.get('bist') == DEAD:
        # openipl stops where the vendor goes on with DRAM that does not work
        cut = next((i for i, x in enumerate(ev) if x == FAIL_MARK), -1)
        good = eo == ev[:cut + 1] and b'[HALT]' in o.uart and v.err == 'stop'
        return package, len(eo), known, 'dead' if good else 'second BIST failure: %d of %d, %s' % (
            len(eo), cut, o.err)
    halted = v.err == o.err == 'halt'
    if resume and halted:
        if restart(eo) is None:
            return package, len(eo), known, 'no reset: %s' % ' | '.join(map(name, eo[-9:]))
        known.add('restart')
        del eo[restart(eo):]
    bad = next((i for i, (a, b) in enumerate(zip(ev, eo)) if a != b), None)
    if bad is None and len(ev) != len(eo):
        bad = min(len(ev), len(eo))
    if bad is None and not odd and (halted or v.err == o.err == 'stop'):
        return package, len(ev), known, 'halt' if halted else None
    cut = slice(max(0, (bad or 0) - 3), (bad or 0) + 4)
    return package, len(ev), known, 'at %s of %d %d, ended %s %s, %s\n  vendor: %s\n  ours:   %s\n%r\n%r' % (
        bad, len(ev), len(eo), v.err, o.err, odd, ' | '.join(map(name, ev[cut])),
        ' | '.join(map(name, eo[cut])), v.uart[-200:].decode('latin1'), o.uart[-200:].decode('latin1'))


def packages(vendor, labels):
    """The packages an image does not stop on."""
    delay = {IMI + vendor.find(DELAY): 2}
    return [b for b in list(range(0x12)) + [0x3F] if Soc(vendor, bond=b, delay=delay, labels=labels,
                                                         limit=1_500_000).run(p.STACK, p.VENDOR_ENTRY).err == 'stop']


def resume_mark(r, good):
    """What TF-A leaves in DRAM at a suspend: where to go on, no checksum asked for."""
    head = [0x5F474953, 0x00525453, MARK_AT, 0, 0, 1, 0x5A5A55AA, 0, 0, 0, 0, 0]
    if not good:
        head[r.choice([0, 1, 5, 6])] ^= 1 << r.randrange(32)
    return {0: struct.pack('<12I', *head)}


def scenarios(kind, b, runs, rmw):
    for seed in range(runs):
        r = random.Random(b << 16 | seed)
        kw = p.scenario(b, seed, rmw)
        kw['limit'] = 4_000_000
        regs = kw.setdefault('regs', {})
        if kind == 'halt':
            regs.update({p.CORNER + 4 * n: r.choice([0, r.getrandbits(16)]) for n in range(0x19, 0x1E)})
            kw['corner'] = r.getrandbits(16)
        elif kind == 'resume':
            kw.pop('bist', None)
            kw['corner'] = kw.get('corner', 0) & 0x3FFF
            regs[p.RTC + 4 * 0x42] = 0xCBA0 | r.getrandbits(4)
            regs[p.CORNER + 4 * 0x30] = r.getrandbits(16)
            regs[reg(0x0006, 0x02)] = r.choice([0, r.getrandbits(16)])
            kw['rtc'] = [r.random() > 0.02 for _ in range(r.choice([0, 400, 6000]))]
            kw['dram'] = resume_mark(r, seed % 4 != 3)
        elif seed == runs - 1:
            kw['bist'] = DEAD
        if kind != 'halt':
            kw['corner'] = kw.get('corner', 0) & 0x3FFF
        yield kw


def main():
    a = argparse.ArgumentParser()
    a.add_argument('vendor')
    a.add_argument('--out', default='build/ifliegen-builds')
    a.add_argument('--runs', type=int, default=6)
    a.add_argument('--only', default='')
    a.add_argument('--kinds', default='plain,halt,resume')
    a.add_argument('--jobs', type=int, default=4)
    a.add_argument('-v', action='store_true')
    a = a.parse_args()
    built, failed = {}, 0
    for path in sorted(glob.glob(a.vendor + '/ipl-*.bin')):
        build = os.path.basename(path)[:-4]
        if a.only not in build:
            continue
        vendor = open(path, 'rb').read()
        if any(x in vendor for x in EMULATORS):
            print('%s: for an emulation platform, not the chip, skipped' % build)
            continue
        labels = steps(vendor)
        if not set(STOPS) & set(labels.values()) or 'bist' not in labels.values():
            print('%s: not a loader for the chip with a table of named steps, skipped' % build)
            continue
        have = packages(vendor, labels)
        if not have or len(have) > len(p.PACKAGES):
            print('%s: does not look at the package, skipped' % build)
            continue
        rmw = set()
        for b in (have[0], have[-1]):
            s = Soc(vendor, bond=b, delay={IMI + vendor.find(DELAY): 2}, labels=labels,
                    efuse=[0xFFFF] * 0x80)
            rmw |= {x[2] & ~3 for x in s.run(p.STACK, p.VENDOR_ENTRY).log if x[0] == 'R'}
        rmw = {x for x in rmw if p.randomise(x)}
        old = any(x[2] == UART_PADS[2] for x in s.log) and not any(x[2] == DDR_SIZE for x in s.log)
        for kind in a.kinds.split(','):
            if kind == 'resume' and NO_RESUME in vendor:
                print('%s resume: the build has none' % build)
                continue
            if kind == 'halt' and REGION_CHECK not in vendor:
                print('%s halt: the build does not look for disabled parts' % build)
                continue
            tz = 'tz_ipl_init_setup' in labels.values()
            again = not old and vendor.count(MODES_AGAIN) > 1
            opt = ('DDR_SET=1 ' * old + 'DDR_MODE_AGAIN=1 ' * again +
                   'TZ_OPEN=1 ' * tz + 'RESUME=0 ' * (NO_RESUME in vendor) +
                   'DISABLED_HALT=1' * (kind == 'halt')).strip()
            if opt not in built:
                out = '%s/%s' % (a.out, (opt or 'plain').replace(' ', '-'))
                subprocess.run(['make', '--no-print-directory', 'SOC=ifliegen', 'OUT=' + out,
                                'CONFIG=TFA=1 ' + opt], check=True, stdout=subprocess.DEVNULL)
                built[opt] = open(out + '/ipl.bin', 'rb').read(), symbols(out + '/ipl.elf')
            ours, sym = built[opt]
            jobs = [(vendor, ours, sym, b, kw, labels, MARK_AT if kind == 'resume' else None, old)
                    for b in have for kw in scenarios(kind, b, a.runs, rmw)]
            total = bad = halts = dead = 0
            seen = {}
            with ProcessPoolExecutor(a.jobs) as ex:
                for package, n, known, why in ex.map(one, jobs, chunksize=2):
                    total += n
                    for k in known:
                        seen[k] = seen.get(k, 0) + 1
                    halts += why == 'halt'
                    dead += why == 'dead'
                    if why in (None, 'halt', 'dead'):
                        continue
                    bad += 1
                    if bad <= (50 if a.v else 1):
                        print('%s %s package %02x: %s' % (build, kind, package, why))
            print('%s %s [%s]: %u packages, %u runs, %u events, %u registers randomised, %u halts on '
                  'both sides, %u failed BIST twice, known: %s, %u mismatches' %
                  (build, kind, opt, len(have), len(jobs), total, len(rmw), halts, dead,
                   ' '.join('%s %d' % x for x in sorted(seen.items())) or 'none', bad), flush=True)
            failed += bad
    sys.exit(bool(failed))


if __name__ == '__main__':
    main()

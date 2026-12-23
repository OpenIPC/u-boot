"""infinity3 (MSC313E, MSC316, MSC318): VENDOR_BUILD names the vendor image, see BUILDS.

tools/infinity3_check.py runs all of them against the matching builds of openipl.
"""
import os
import random

from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
                               UC_ARM_REG_SP)

from emu import DRAM, IMI, TIMER, UART, reg
from emu import Soc as Base

# main, delay, first instruction after the BIST, step_code, DDR_SET, DDR type or None for the eFuses
BUILDS = {
    'gd156225-qfn64': (0x2E28, 0x3388, 0x3106, 0x10C, 0, 0x01),
    'gd156225-ext': (0x2E28, 0x3388, 0x3106, 0x10C, 0, 0x32),
    'gd156225-efuse': (0x2E28, 0x3424, 0x3124, 0x10C, 0, None),
    'gbf16da4-qfn64': (0x2D38, 0x328C, 0x300A, 0x10C, 1, 0x01),
    'gbf16da4-efuse': (0x2D38, 0x3328, 0x3028, 0x10C, 1, None),
    'gfe85e62-efuse': (0x2D1C, 0x330C, 0x300C, 0x10C, 4, None),
    'g125032b-efuse': (0x2D20, 0x3304, 0x300C, 0x10C, 2, None),
    'g0c706bb-qfn64': (0x3228, 0x36C0, 0x3502, 0x108, 3, 0x01),
}
MAIN, DELAY, STOP, STEP, DDR_SET, DDR_TYPE = BUILDS[os.environ.get('VENDOR_BUILD', 'gd156225-efuse')]
RESUME = os.environ.get('RESUME') == '1'

EFUSE = reg(0x0020, 0)
FUSED_TYPE = EFUSE + 4 * 5
WAKE = reg(0x000E, 0x12)
WAKE_LO, WAKE_HI = reg(0x000E, 0x3B), reg(0x000E, 0x3C)
PM_FLAGS = reg(0x000E, 0x09)
BIST = reg(0x1012, 0x70)
CAL = reg(0x1011, 0x3C)
LANE = reg(0x1010, 0x60)
KERNEL = DRAM + 0x1000000

STACK = IMI + 0xD000
VENDOR_ENTRY = IMI + MAIN + 1
VENDOR_DELAYS = {IMI + DELAY: 1}
VENDOR_STOP = IMI + STOP
VENDOR_END = ('stop',)
# as fused: bits 11:10, then 7:5 of 0020.05
FUSED = [a << 10 | b << 5 for a, bs in ((0, range(8)), (1, (0, 1, 2, 4, 5)),
                                        (2, (1, 2, 4, 5)), (3, range(8))) for b in bs]
UNKNOWN = [a << 10 | b << 5 for a, b in ((1, 3), (1, 6), (1, 7), (2, 0), (2, 3), (2, 6), (2, 7))]
PACKAGES = FUSED if DDR_TYPE is None else [0]
PROBE_PACKAGES = (0x000, 0x420, 0xC00) if DDR_TYPE is None else (0,)
KEEP = {BIST, CAL, WAKE, reg(0x0038, 0x70)}


def randomise(a):
    return a not in KEEP and not EFUSE <= a < EFUSE + 0x200 and \
        a & ~0x1FF != UART and not TIMER <= a < TIMER + 8


class Soc(Base):
    def __init__(self, image, bond=0, efuse=None, lanes=None, **kw):
        self.bond, self.efuse = bond, efuse
        self.lanes = lanes or [[0x1234, 0x5678, 0x10], [0x9ABC, 0xDEF0, 0x20]]
        super().__init__(image, **kw)

    def setup(self):
        self.poke(reg(0x0038, 0x70), 0x20)
        for i, v in enumerate(self.efuse or []):
            self.poke(EFUSE + 4 * i, v)
        self.poke(FUSED_TYPE, self.peek(FUSED_TYPE) & ~0xCE0 | self.bond)
        self.u.mem_write(KERNEL, b'\xf0\x01\xf0\xe7')

    def args(self, *v):
        self.u.reg_write(UC_ARM_REG_SP, STACK)
        for r, x in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), v):
            self.u.reg_write(r, x & 0xFFFFFFFF)

    def on_read(self, a, size):
        if LANE < a <= LANE + 12:
            self.poke(a, self.lanes[self.peek(LANE) & 1][(a - LANE) // 4 - 1])

    def on_write(self, a, size, v):
        if a == BIST and v & 1:
            self.after(BIST, v | 0x8000)
        elif a == CAL and v & 1:
            self.after(CAL, v | 0x8000)


def probe():
    return dict(efuse=[0xFFFF] * 0x20)


def scenario(package, seed, rmw):
    r = random.Random(package << 16 | seed)
    if seed == 0:
        return dict(dram_mb=64)
    return dict(dram_mb=r.choice([32, 64, 128, 256, 512]),
                efuse=[r.getrandbits(16) for _ in range(0x20)],
                lanes=[[r.getrandbits(16) for _ in range(3)] for _ in range(2)],
                regs={a: r.getrandbits(16) for a in sorted(rmw)})


def wake(image, seed, **kw):
    """A wake-up: a mark in the PM mailbox, and the kernel's address next to it."""
    r = random.Random(seed)
    regs = {a: r.getrandbits(16) for a in range(reg(0x000E, 0), reg(0x0010, 0), 4)}
    regs.update({reg(b, n): r.getrandbits(16) for b in (0x1010, 0x1012) for n in range(0x60)})
    regs.update({WAKE: r.choice([0xBABE, 0xBABE, 1, 0x5A]),
                 WAKE_LO: KERNEL & 0xFFFF, WAKE_HI: KERNEL >> 16})
    return Soc(image, bond=PACKAGES[seed % len(PACKAGES)], regs=regs,
               efuse=[r.getrandbits(16) for _ in range(0x20)], **kw)


def events(soc):
    return [x for x in soc.log if x[0] != 'R']


def extra_checks(vendor, ours, sym):
    v, o, bad = Soc(vendor), Soc(ours), 0
    for code in range(32):
        for delta in (-4, -2, 0, 2, 4):
            got = o.call(sym['step_code'], code, delta)
            v.poke(0x1F2020B0, (code & 0xF) << 8)
            v.poke(0x1F2021BC, (code >> 4) << 14)
            v.args(14, 0x1F2020B0, 8, delta)
            v.call(IMI + STEP, 14, 0x1F2020B0)
            want = v.peek(0x1F2020B0) >> 8 & 0xF | (v.peek(0x1F2021BC) >> 14 & 1) << 4
            if got != want:
                print('step_code(%d, %d): vendor %d, ours %d' % (code, delta, want, got))
                bad += 1
    if DDR_TYPE is None:
        for bond in UNKNOWN:
            s = Soc(ours, bond=bond, delay=sym['delay_ticks'], stop=sym['halt'],
                    skip_delays=True).run(STACK, sym['entry'])
            if s.err != 'stop' or any(x[2] >> 9 == 0x1F202400 >> 9 for x in s.log):
                print('unknown fuses %03x: ended %s' % (bond, s.err))
                bad += 1
    for seed in range(40 if RESUME else 0):
        v = wake(vendor, seed, delay=VENDOR_DELAYS, stop=VENDOR_STOP).run(STACK, VENDOR_ENTRY)
        o = wake(ours, seed, delay=sym['delay_ticks'], stop=sym['ddr_done']).run(STACK, sym['entry'])
        if events(v) != events(o) or v.err != o.err or \
                v.err not in ('stop', 'Invalid instruction (UC_ERR_INSN_INVALID) at pc %08x' % KERNEL):
            a, b = events(v), events(o)
            n = next((i for i, x in enumerate(zip(a, b)) if x[0] != x[1]), min(len(a), len(b)))
            bad += 1
            if bad <= 3:
                print('wake-up seed %d: %d vs %d events, first difference at %d (vendor ended %s, '
                      'ours %s)' % (seed, len(a), len(b), n, v.err, o.err))
                for who, x in ('vendor:', a), ('ours:  ', b):
                    print(' ', who, ' | '.join('%s%d %08x = %x' % (y[0], 8 * y[1], y[2], y[3])
                                               for y in x[n:n + 30]))
    return bad

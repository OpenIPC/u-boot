"""infinity6c (SSC377, SSC378): the vendor image compared with is IPL g53bc6fb."""
import random

from emu import TIMER, UART
from emu import Soc as Base

BOND = 0x1F203D20
EFUSE = 0x1F204600
BIST = 0x1F2025C0
RTC_TRIM = 0x1F0068C0

STACK = 0xA0018000
VENDOR_ENTRY = 0xA00000AC
VENDOR_DELAYS = {0xA000093C: 1}
VENDOR_END = ('GIC',)
VENDOR_STEP = 0xA000079A
RD_SKEW = range(0x1F202140, 0x1F202150)
WR_DQM = 0x1F2021B0
PACKAGES = [0x00, 0x01, 0x04, 0x05, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0F,
            0x2A, 0x2B, 0x2F, 0x31, 0x35, 0x38]
PROBE_PACKAGES = (0x00, 0x05)
# registers whose reset value steers a branch or is a status, left at 0
KEEP = {BOND, 0x1F203E64, 0x1F203E68, 0x1F203E6C, 0x1F203E70, 0x1F203E74,
        0x1F2025C0, 0x1F2025DC, 0x1F2020CC, 0x1F006008, 0x1F000C04,
        0x1F0068C4, 0x1F2023A0}


def randomise(a):
    return a not in KEEP and not EFUSE <= a < EFUSE + 0x200 and \
        a & ~0x1FF != UART and not TIMER <= a < TIMER + 8


class Eyes:
    """Per-bit pass windows, in phase steps, for read and write training."""

    def __init__(self, rng=None, phases=40):
        r = rng or random.Random(0)
        self.phases = phases
        self.rd, self.wr = [], []
        base_r, base_w = r.randint(8, 12), r.randint(3, 5)
        for _ in range(16):
            lo = base_r + r.randint(-3, 3)
            self.rd.append((lo, lo + r.randint(8, 16)))
            lo = base_w + r.randint(-1, 1)
            self.wr.append((lo, lo + r.randint(3, 6)))

    @staticmethod
    def fails(win, step):
        return sum(1 << b for b, (lo, hi) in enumerate(win) if not lo <= step <= hi)


class Soc(Base):
    def __init__(self, image, bond=0, eyes=None, efuse=None, **kw):
        self.bond, self.eyes, self.efuse = bond, eyes, efuse
        super().__init__(image, **kw)

    def setup(self):
        self.poke(BOND, self.bond)
        self.poke(0x1F00683C, 1)
        for i, v in enumerate(self.efuse or []):
            self.poke(EFUSE + 4 * i, v)
        if self.eyes:
            self.poke(0x1F2020CC, self.eyes.phases)

    def on_write(self, a, size, v):
        if a == BIST and v & 1:
            self.bist(v)
        elif a == RTC_TRIM and v & 1:
            self.poke(RTC_TRIM + 4, 1)
        elif a == RTC_TRIM + 8 and v & 1:
            self.poke(RTC_TRIM + 4, 0)

    def bist(self, v):
        fail = 0
        if self.eyes and v & 0x80:
            if self.peek(0x1F202120) & 1:
                step = 2 * (self.peek(0x1F20205C) & 0xF) + (self.peek(0x1F2021A0) & 0xF)
                fail = Eyes.fails(self.eyes.wr, step)
            else:
                fail = Eyes.fails(self.eyes.rd, self.peek(0x1F2020D8) & 0xFF)
        self.poke(0x1F2025DC, fail)
        self.after(BIST, v | 0x8000)


def probe():
    return dict(eyes=Eyes(), efuse=[0xFFFF] * 0x60)


def scenario(bond, seed, rmw):
    r = random.Random(bond << 16 | seed)
    if seed == 0:
        return dict(eyes=Eyes(r), dram_mb=128)
    return dict(eyes=Eyes(r, phases=r.randint(30, 80)),
                dram_mb=r.choice([32, 64, 128, 256, 512]),
                efuse=[r.getrandbits(16) for _ in range(0x60)],
                regs={a: r.getrandbits(16) for a in sorted(rmw)})


def stress_scenario(seed):
    r = random.Random(seed)
    e = Eyes(r, phases=r.randint(20, 127))

    def win(first, width):
        lo = r.randint(0, first)
        return lo, lo + r.randint(0, width)

    if seed % 3 == 0:
        e.rd = [win(60, 50) for _ in range(16)]
    elif seed % 3 == 1:
        e.wr = [win(9, 8) for _ in range(16)]
    else:
        late = r.randint(5, 12)
        centres = [r.randint(max(1, late - 6), late) for _ in range(8)]
        centres[r.randrange(8)] = late
        centres += [r.randint(max(1, late - 3), late) for _ in range(8)]
        e.wr = [(c - 1, c + 1) for c in centres]
        if seed & 1:
            e.wr = e.wr[8:] + e.wr[:8]
    if seed % 7 == 0:
        e.rd[3] = (200, 201)
    if seed % 11 == 0:
        e.wr[9] = (20, 21)
    return dict(eyes=e)


def tolerated(ev, eo, uart):
    if len(ev) != len(eo):
        return False
    for a, b in zip(ev, eo):
        if a == b:
            continue
        if a[:3] != b[:3]:
            return False
        if a[2] in RD_SKEW and 'Err, skew' in uart:
            continue
        if a[2] == WR_DQM and a[3] > 0xFF:
            continue
        return False
    return True


def extra_checks(vendor, ours, sym):
    v, o, bad = Soc(vendor), Soc(ours), 0
    for code in range(32):
        for delta in (-6, -4, -2, 0, 2, 4, 6):
            if v.call(VENDOR_STEP, code, delta) != o.call(sym['step_code'], code, delta):
                print('step_code(%d, %d) differs' % (code, delta))
                bad += 1
    return bad

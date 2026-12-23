"""ifliegen (SSC034A, SSC034B): the vendor image compared with is IPL 08aca68 for NOR."""
import random

from emu import DRAM, UART, reg
from emu import Soc as Base
from profiles import ifado

BOND = reg(0x101E, 0x48)
CORNER = reg(0x101F, 0)
EFUSE = reg(0x1023, 0)
BIST = reg(0x1668, 0)
URDMA = reg(0x1107, 0)
RTC = reg(0x0034, 0)
WDT_CAUSE = reg(0x0030, 0x02)

STACK = 0xA0018000
VENDOR_ENTRY = 0xA0000020
VENDOR_DELAYS = {0xA0004B72: 2}
VENDOR_STOP = 0xA00052B8
VENDOR_END = ('stop',)
PACKAGES = [0x00, 0x01, 0x04, 0x05, 0x09, 0x0A, 0x0D, 0x0E]
PROBE_PACKAGES = (0x00, 0x09)
PATTERN = b'\xa5\x5a\xa5\x5a'
KEEP = {BOND, WDT_CAUSE, RTC + 4 * 0x42, RTC + 4 * 0x31, BIST + 4 * 0x59, reg(0x1012, 0x01)} | {
    CORNER + 4 * n for n in (0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x70)}


def randomise(a):
    return a not in KEEP and not EFUSE <= a < EFUSE + 0x200 and a & ~0x1FF not in (UART, URDMA)


class Soc(ifado.Soc):
    """bist: results of the whole-DRAM self-tests, in turn: 'ok' or 'fail'.

    rtc: for each poll of 0034.31, whether the RTC follows what was asked of it.
    """

    def __init__(self, image, bond=0, efuse=None, corner=0, high=0, bist=(), polls=0,
                 rtc=(), dram=None, **kw):
        self.bond, self.efuse, self.corner = bond | high << 6, efuse, corner
        self.results, self.polls, self.left = list(bist), polls, 0
        self.blocks, self.block, self.stale = {}, (0, 0), False
        self.rtc, self.rtc_busy = list(rtc), 0
        kw.setdefault('skip_delays', True)
        Base.__init__(self, image, **kw)
        self.poke(UART + 0x18, 3)
        for a, v in (dram or {}).items():
            self.u.mem_write(DRAM + a, v)

    def setup(self):
        self.poke(BOND, self.bond)
        self.poke(CORNER + 4 * 0x70, self.corner)
        for i, v in enumerate(self.efuse or []):
            self.poke(EFUSE + 4 * i, v)

    def rd(self, u, t, a, size, v, d):
        if a & ~0x1FF == URDMA:
            if a == URDMA + 0x70:
                self.poke(a, 1)
            return
        super().rd(u, t, a, size, v, d)

    def wr(self, u, t, a, size, v, d):
        if a == URDMA + 0x5C:
            self.uart.append(v & 0xFF)
            return
        super().wr(u, t, a, size, v, d)

    def on_write(self, a, size, v):
        if a == RTC + 4 * 0x30:
            self.rtc_busy = 1
        elif a == RTC + 4 * 0x32:
            self.rtc_busy = 0
        elif a == BIST + 4 * 0x50 and v & 1:
            r = [self.peek(BIST + 4 * n) for n in range(0x50, 0x5A)]
            at, n = r[7] << 10 | r[8] << 26, r[4] << 4 | r[5] << 20
            self.left, self.result = self.polls, 'ok'
            if n == 16:
                self.dram_wr(self.u, 0, DRAM + at % (self.dram_mb << 20), 4, 0x5AA55AA5, None)
                self.u.mem_write(DRAM + at % (self.dram_mb << 20), PATTERN * 4)
            elif self.results:
                self.result = self.results.pop(0)
            self.poke(BIST + 4 * 0x59, 0)

    def on_read(self, a, size):
        if a == RTC + 4 * 0x31:
            follows = self.rtc.pop(0) if self.rtc else True
            self.poke(a, self.rtc_busy ^ (not follows))
        elif a == BIST + 4 * 0x59:
            if self.left:
                self.left -= 1
            else:
                self.poke(a, 4 if self.result == 'ok' else 6)


def probe():
    return dict(efuse=[0xFFFF] * 0x80, delay=VENDOR_DELAYS, stop=VENDOR_STOP)


def scenario(bond, seed, rmw):
    r = random.Random(bond << 16 | seed)
    if seed == 0:
        return {}
    return dict(dram_mb=r.choice([32, 64, 128, 256]), polls=r.randint(0, 3),
                high=r.getrandbits(10), corner=r.getrandbits(14) | r.choice([0, 0xC000]),
                efuse=[r.getrandbits(16) for _ in range(0x80)],
                bist=r.choice([(), (), ('fail',)]),
                regs={a: r.getrandbits(16) for a in sorted(rmw)})

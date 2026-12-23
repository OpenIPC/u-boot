"""ifado (SSC373, SSC375): the vendor image compared with is IPL 6d40100 (g1952c8f)."""
import random
import struct

from unicorn.arm_const import UC_ARM_REG_CPSR

from emu import UART
from emu import Soc as Base

BOND = 0x1F203D20
CORNER = 0x1F004400
EFUSE = 0x1F004600
BIST = 0x1F2025C0

STACK = 0xA00155E0
VENDOR_ENTRY = 0xA0000050
VENDOR_DELAYS = {0xA0001188: 2}
VENDOR_STOP = 0xA0003268
VENDOR_END = ('stop',)
PACKAGES = [0x10, 0x11, 0x14, 0x15, 0x18, 0x19]
PROBE_PACKAGES = (0x10, 0x15)
KEEP = {BOND, BIST, 0x1F2020CC} | {CORNER + 4 * n for n in (0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x70)}


def randomise(a):
    return a not in KEEP and not EFUSE <= a < EFUSE + 0x200 and a & ~0x1FF != UART


class Soc(Base):
    """bist: results of the self-test runs, in turn: 'ok', 'fail' or 'hang'."""

    def __init__(self, image, bond=0, efuse=None, corner=0, high=0, bist=(), polls=0, **kw):
        self.bond, self.efuse, self.corner = bond | high << 7, efuse, corner
        self.results, self.polls, self.left = list(bist), polls, 0
        kw.setdefault('skip_delays', True)
        super().__init__(image, **kw)
        self.poke(UART + 0x18, 3)

    def setup(self):
        self.poke(BOND, self.bond)
        self.poke(CORNER + 4 * 0x70, self.corner)
        for i, v in enumerate(self.efuse or []):
            self.poke(EFUSE + 4 * i, v)

    def on_write(self, a, size, v):
        if a == BIST and v & 1:
            self.result = self.results.pop(0) if self.results else 'ok'
            self.left = self.polls

    def on_read(self, a, size):
        if a != BIST:
            return
        if self.left:
            self.left -= 1
        elif self.result != 'hang':
            self.poke(BIST, 0x8003 if self.result == 'ok' else 0xC003)


def probe():
    return dict(efuse=[0xFFFF] * 0x80, delay=VENDOR_DELAYS, stop=VENDOR_STOP)


def scenario(bond, seed, rmw):
    r = random.Random(bond << 16 | seed)
    if seed == 0:
        return {}
    return dict(dram_mb=r.choice([64, 128, 256]), polls=r.randint(0, 40),
                high=r.getrandbits(9),
                corner=r.getrandbits(14) | r.choice([0, 0xC000]),
                efuse=[r.getrandbits(16) for _ in range(0x80)],
                bist=r.choice([(), (), ('fail',), ('hang',)]),
                regs={a: r.getrandbits(16) for a in sorted(rmw)})

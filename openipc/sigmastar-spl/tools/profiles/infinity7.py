"""infinity7: the vendor images compared with are the IPLs of g134795b, one per DRAM type."""
import random

from unicorn.arm_const import UC_ARM_REG_CPSR

from emu import DRAM, TIMER, UART
from emu import Soc as Base

CORNER = 0x1F203E00
BOND = 0x1F203D20
BDMA = 0x1F200400
BIST = 0x1F2CD140
CLKTEST = 0x1F203DC0
PHY_LOCK = 0x1F207804

STACK = 0xA0018000
VENDOR_ENTRY = 0xA0001CD1
VENDOR_DELAYS = {0xA0000DA8: 1}
# by the image's size: DDR4, LPDDR4
VENDOR_STOP = {0x50D0: 0xA0003EC8, 0x51F0: 0xA0003FDC}
VENDOR_END = ('stop',)
PACKAGES = [0]
PROBE_PACKAGES = (0,)
# resets that steer a branch or a poll, and the counters
KEEP = {BOND, 0x1F006008, 0x1F000C04, 0x1F2CD164, PHY_LOCK, CLKTEST + 4, 0x1F204440,
        0x1F0071C0}

# source and channel of the frequency counter: the count a PLL that runs gives
COUNTS = {(2, 2): 2000, (2, 0): 0x208D, (3, 3): 0x1046, (3, 5): 2000, (3, 6): 2000,
          (2, 1): 0x215 * 4000 // 0x120}


def randomise(a):
    return a not in KEEP and not CORNER <= a < CORNER + 0x200 and a & ~0x7F != BDMA and \
        a & ~0x1FF != UART and not TIMER <= a < TIMER + 8


IT_STATE = 0x0600FC00


def leaves_it(hook):
    """Unicorn keeps the IT state of a hooked access and skips code after the block."""
    def run(self, u, *a):
        hook(self, u, *a)
        v = u.reg_read(UC_ARM_REG_CPSR)
        if v & IT_STATE:
            u.reg_write(UC_ARM_REG_CPSR, v & ~IT_STATE)
    return run


class Soc(Base):
    """pll: {(source, channel): checks that fail first}; phy: the same for the DDR PLLs."""

    rd, wr, dram_wr = map(leaves_it, (Base.rd, Base.wr, Base.dram_wr))

    def __init__(self, image, bond=0, size=1 << 30, efuse=None, pll=None, phy=0, bist=4,
                 stop=None, **kw):
        self.bond, self.size, self.efuse = bond, size, efuse
        self.pll, self.phy, self.bist_end = dict(pll or {}), phy, bist
        self.high = {}
        if isinstance(stop, dict):
            stop = stop[len(image)]
        super().__init__(image, dram_mb=min(size >> 20, 512), stop=stop, **kw)
        self.poke(UART + 0x18, 3)

    def setup(self):
        for a in (0x40000000, 0x60000000):
            self.u.mem_map(a, 0x1000)
        self.poke(BOND, self.bond)
        for i, v in enumerate(self.efuse or []):
            self.poke(CORNER + 4 * i, v)
        self.poke(BDMA + 4, 8)
        self.poke(0x1F204440, 0x1000)

    def on_read(self, a, size):
        if a == PHY_LOCK:
            self.poke(a, 0 if self.phy > 0 else 0x66)
            self.phy -= 1

    def on_write(self, a, size, v):
        if a == CLKTEST + 1 and not v:
            src = self.peek(CLKTEST + 0x1C) & 0x3F, self.peek(CLKTEST + 0x14) & 0xFF
            if src in COUNTS:
                n = self.pll.get(src, 0)
                self.pll[src] = n - 1
                self.poke(CLKTEST + 4, COUNTS[src] if n <= 0 else COUNTS[src] // 2)
        elif a == BIST and v & 1:
            self.after(BIST + 0x24, self.bist_end)
        elif a == BDMA and v & 1:
            self.bdma()

    def spots(self, off):
        """The CPU's addresses for an offset in DRAM, which repeats every size bytes."""
        return [x + off for x in range(DRAM, 0xA0000000, self.size)
                if x + off < 0x40000000 or (x + off) & ~0xFFF in (0x40000000, 0x60000000)]

    def bdma(self):
        r = [self.peek(BDMA + 4 * i) for i in range(0x1C)]
        mode, n = r[2] & 0xFF, r[8] | r[9] << 16
        src = (r[4] | r[5] << 16) + (r[0x1A] << 32)
        dst = ((r[6] | r[7] << 16) + (r[0x1B] << 32)) % self.size
        if mode == 4:
            data = (r[10] | r[11] << 16).to_bytes(4, 'little') * (n // 4)
        else:
            data = self.high.get(src % self.size, bytes(n))
        self.high[dst] = data
        for x in self.spots(dst):
            self.u.mem_write(x, data)


def fuses(r):
    f = [r.getrandbits(16) for _ in range(0x80)]
    f[0x19] &= ~3
    f[0x45] = r.choice([0, 1, 1, 2]) << 14 | f[0x45] & 0x3FFF
    if r.random() < .5:
        # rule 1 or 3, with nothing but the two blocks that are switched off
        two = r.random() < .5
        f[0x19] = 0x103 if two else r.choice([1, 2])
        f[0x1C if two else 0x1A] = r.randrange(4)
        f[0x1D if two else 0x1B] = 0
    return f


def probe():
    return dict(stop=VENDOR_STOP, efuse=[0xFFFF] * 0x19 + [0] * 0x28 + [0xFFFF] * 0x3F)


def scenario(bond, seed, rmw):
    r = random.Random(seed)
    if seed == 0:
        return {}
    return dict(size=1 << r.randint(25, 36), efuse=fuses(r),
                pll={k: r.choice([0, 0, 0, 1, 2, 19]) for k in COUNTS},
                phy=r.choice([0, 0, 1, 5]),
                regs={a: r.getrandbits(32 if a >> 16 == 0x1F35 else 16) for a in sorted(rmw)})

"""infinity2m (SSD201, SSD202D, SSR621Q): the vendor's three code lines, IPL g6759541 (SDK),
gf77b33a (Xiongmai) and g8e04b60 (NVR). LINE in the environment picks the packages."""
import os
import random

from unicorn.arm_const import UC_CPU_ARM_CORTEX_A7

from emu import TIMER, UART, reg
from emu import Soc as Base

BOND = reg(0x101E, 0x48)
FUSE_CTRL = reg(0x0020, 3)
FUSES = [reg(0x0020, n + i) for n in (4, 6, 8, 0xA, 0x16, 0x18, 0x1A, 0x1C) for i in (0, 1)]
BIST = reg(0x1012, 0x70)
USB_OFF = reg(0x141F, 0)
TIMER_DIV = reg(0x0030, 0x16)
PROGRESS = reg(0x1004, 0)

LINES = {'sdk': (0x1D, 0x1E), 'xm': (0x1B, 0x1D, 0x1E, 0x1F), 'nvr': (0x1D, 0x1E, 0x1F)}
SETS = {'sdk': 1, 'xm': 2, 'nvr': 3}
LINE = os.environ.get('LINE', 'sdk')

STACK = 0xA0015000
VENDOR_ENTRY = 0xA0000040
VENDOR_STOP = 0xA000014C
VENDOR_END = ('stop',)
DELAYS = (0x1570, 0x1CDC, 0x21B4, 0x12CC)
VENDOR_DELAYS = {}
PACKAGES = [int(x, 16) for x in os.environ['BONDS'].split()] if 'BONDS' in os.environ \
    else list(LINES[LINE])
PROBE_PACKAGES = PACKAGES
KEEP = {BOND, BIST, FUSE_CTRL, reg(0x0030, 2), reg(0x0006, 1), reg(0x0012, 0)} | set(FUSES)


def vendor_delay(image):
    for a in DELAYS:
        if any(image[a + i:a + i + 4] == b'\x48\x60\x00\x1f' for i in range(0x30, 0x40, 2)):
            return {0xA0000000 + a: 1}
    return {}


def randomise(a):
    return a not in KEEP and a & ~0x1FF != UART and not TIMER <= a < TIMER + 8


class Soc(Base):
    CPU = UC_CPU_ARM_CORTEX_A7
    TICKS_PER_READ = 100

    def __init__(self, image, bond=0, fuses=None, reset=0, usb=0x18, bist=0, delay=None, **kw):
        self.bond, self.usb, self.reset, self.bist = bond, usb, reset, bist
        self.fuses = fuses or [0] * 32
        super().__init__(image, delay=vendor_delay(image) or delay, skip_delays=True, **kw)

    def setup(self):
        self.poke(BOND, self.bond)
        self.poke(reg(0x0030, 2), self.reset & 1)
        self.poke(reg(0x0006, 1), self.reset >> 1 & 1)
        self.poke(reg(0x0012, 0), self.reset & 2)

    def rd(self, u, t, a, size, v, d):
        if a == USB_OFF:
            self.poke(a, self.usb)
        if a in FUSES:
            i = FUSES.index(a) + (16 if self.peek(FUSE_CTRL) & 0x100 else 0)
            self.poke(a, self.fuses[i])
        super().rd(u, t, a, size, v, d)

    def wr(self, u, t, a, size, v, d):
        if a == TIMER_DIV:
            self.log.append(('W', size, a, v))
        super().wr(u, t, a, size, v, d)

    def on_write(self, a, size, v):
        if a in (PROGRESS, FUSE_CTRL):
            self.log.pop()
        elif a == BIST and v & 1:
            self.after(BIST, v | 0x8000 | self.bist)

    def done(self, why):
        if why == 'stop':
            self.log.append(('W', 2, FUSE_CTRL, self.peek(FUSE_CTRL)))
        super().done(why)


def probe():
    return dict(fuses=[0xFFFF] * 32, stop=VENDOR_STOP)


def allowed(fuses):
    """Fuse codes the vendor image runs with instead of stopping for good."""
    off, strap, region = fuses[1] & 7, fuses[1] >> 3 & 3, fuses[1] >> 5 & 3
    wide = strap in (0, 3)
    if off in (5, 6) or off == (3 if wide else 2):
        return False
    return off != 4 if LINE == 'nvr' else region != 1


def scenario(bond, seed, rmw):
    r = random.Random(bond << 16 | seed)
    if seed == 0:
        return dict(dram_mb=128)
    while True:
        fuses = [r.getrandbits(16) for _ in range(32)]
        if seed % 5 == 1:
            fuses = [0xFFFF & (x | y) for x, y in
                     zip(fuses, [r.getrandbits(16) | r.getrandbits(16) for _ in range(32)])]
        if allowed(fuses):
            break
    return dict(dram_mb=r.choice([32, 64, 128, 256, 512]), fuses=fuses,
                reset=r.randrange(4), usb=r.choice([0, 8, 0x10, 0x18, 0xE7, 0xFF]),
                regs={a: r.getrandbits(16) for a in sorted(rmw)})

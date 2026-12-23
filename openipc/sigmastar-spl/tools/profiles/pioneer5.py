"""pioneer5: the vendor images compared with are the IPLs of g380680f, one per DRAM board."""
import random

from unicorn.arm_const import UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC

from profiles import infinity7

EFUSE = 0x1F204600
CORNER = 0x1F203E00
HALF = 0x1F2C20F8
RTC_TRIM = 0x1F0068C0
RESUME = 0x1F006904
USB_RESET = 0x1F284000
CLKTEST = infinity7.CLKTEST

STACK = 0xA0018000
VENDOR_ENTRY = 0xA0002E41
VENDOR_DELAYS = {0xA00007DC: 1}
VENDOR_STOP = 0xA0001E58
VENDOR_END = ('stop',)
PACKAGES = [0]
PROBE_PACKAGES = (0,)
KEEP = infinity7.KEEP | {RTC_TRIM + 4, RESUME, USB_RESET}


def randomise(a):
    return infinity7.randomise(a) and a not in KEEP and not EFUSE <= a < EFUSE + 0x200


class Soc(infinity7.Soc):
    """halves: the bytes behind the low and the high 16 data lines, 0 for none there."""

    def __init__(self, image, halves=(1 << 29, 1 << 29), trims=None, resume=False,
                 rtc_late=0, fro=0x3E8, **kw):
        self.halves, self.trims, self.resume = halves, trims, resume
        self.rtc_late, self.fro = rtc_late, fro
        super().__init__(image, size=halves[0] or 1 << 25, **kw)

    def setup(self):
        super().setup()
        self.u.reg_write(UC_ARM_REG_C1_C0_2, 0xF00000)
        self.u.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
        for i, v in enumerate(self.trims or []):
            self.poke(EFUSE + 4 * i, v)
        if self.resume:
            self.poke(RESUME, 0xBABE)

    def on_read(self, a, size):
        super().on_read(a, size)
        if a == RTC_TRIM + 4 and self.rtc_set is not None:
            self.rtc_wait -= 1
            if self.rtc_wait < 0:
                self.poke(a, self.rtc_set)
                self.rtc_set = None

    rtc_set, rtc_wait = None, 0

    def on_write(self, a, size, v):
        super().on_write(a, size, v)
        if a in (RTC_TRIM, RTC_TRIM + 8) and v & 1:
            to = a == RTC_TRIM
            if self.rtc_set != to:
                self.rtc_set, self.rtc_wait = to, self.rtc_late
                self.rtc_late //= 2
        elif a == CLKTEST + 1 and v:
            self.poke(CLKTEST + 4, self.fro)
        elif a == HALF and v & 0x70 == 0x70:
            self.high.clear()
            self.size = self.halves[v >> 1 & 1]
            for x in range(25, 31):
                self.u.mem_write(0x20000000 + (1 << x), bytes(16))
            self.u.mem_write(0x20000000, bytes(0x1000))

    def bdma(self):
        if self.size:
            super().bdma()


def probe():
    return dict(stop=VENDOR_STOP, trims=[0xFFFF] * 0x80)


def scenario(bond, seed, rmw):
    r = random.Random(seed)
    if seed == 0:
        return {}
    f = [0] * 0x80
    if r.random() < .5:
        # the rules halt on any fused-off block; the rest is what the others leave behind
        f[0x19] = r.choice([0x003, 0x303, 0])
        f[0x1C], f[0x1D] = r.getrandbits(16), r.getrandbits(16)
    n = r.randint(25, 34)
    regs = {a: r.getrandbits(32 if a >> 16 == 0x1F35 else 16) for a in sorted(rmw)}
    regs[USB_RESET] = r.choice([0, 0x08, 0x10, 0xE7])
    trims = [r.getrandbits(16) for _ in range(0x80)]
    # the vendor gives port 2 the value of port 0, see extra_checks
    trims[0x51] = trims[0x51] & 0xFF80 | trims[0x50] & 0x7F
    return dict(halves=r.choice([(1 << n, 1 << n), (1 << n, 0), (0, 1 << n),
                                 (1 << n, 1 << r.randint(25, 34))]),
                efuse=f, trims=trims, resume=r.random() < .3,
                rtc_late=r.choice([0, 0, 3, 99, 150]), fro=r.getrandbits(16), regs=regs)


def extra_checks(vendor, ours, sym):
    """With values of their own, USB port 2's trim is all that differs from the vendor."""
    trims = [0] * 0x80
    trims[0x50], trims[0x51] = 0x9191, 0x00A5
    logs = [[x for x in s.log if x[0] != 'R'] for s in
            (Soc(vendor, trims=trims, delay=VENDOR_DELAYS, stop=VENDOR_STOP).run(STACK, VENDOR_ENTRY),
             Soc(ours, trims=trims, delay=sym['delay_ticks'], stop=sym['ddr_done']).run(STACK, sym['entry']))]
    off = [(a[2], a[3] >> 8 & 0x7F, b[3] >> 8 & 0x7F) for a, b in zip(*logs) if a != b]
    ok = len(logs[0]) == len(logs[1]) and off == [(0x1F286F24, 0x11, 0x25)] * 2
    print('USB port 2 trim: %s' % ('as intended' if ok else off))
    return not ok

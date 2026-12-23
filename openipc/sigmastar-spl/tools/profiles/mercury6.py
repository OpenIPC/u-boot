"""mercury6 (SSC359G, SSM6xx): four vendor builds of the IPL are known, see BUILDS."""
import random
import struct

from unicorn import UC_HOOK_MEM_WRITE, UC_MEM_WRITE
from unicorn.arm_const import UC_ARM_REG_CPSR, UC_ARM_REG_PC

from emu import DRAM, IMI, TIMER, UART
from emu import Soc as Base

BOND = 0x1F203D20
EFUSE = 0x1F203E00
BIST = 0x1F2025C0
RESUME = 0x1F006904
CHIP_REV = 0x1F003C04
TRAINED = 0x1F2025FC
LAST = 0x1F000000 + 0x101E * 0x200 + 0x6C * 4
MIU_IDLE = 0x1F202740
REMAPPED = 0x35000000
RAM_SPAN = 0x80000000

STACK = 0xA0018000
VENDOR_ENTRY = 0xA0000078
VENDOR_DELAYS = {0xA000096C: 1}
VENDOR_END = ('trained',)
VENDOR_STEP = 0xA0000FA0
PACKAGES = [0x00, 0x01, 0x10, 0x11, 0x27, 0x30, 0x31, 0x08, 0x2F]
EXTERNAL = 0x27
PROBE_PACKAGES = (0x00, 0x27)
SIZES = [32, 64, 128, 256, 512, 1024]
# version string: (set, delay function, packages, DRAM sizes, fused-off blocks accepted)
BUILDS = {
    b'ga0090c8': (0, 0xA000096C, PACKAGES, SIZES, 0x0F1C),
    b'g8dc66fe': (1, 0xA0000930, [0x00, 0x01, 0x11, 0x27, 0x30, 0x31], SIZES, 0x0F18),
    b'g30af48a': (2, 0xA0000930, [0x01, 0x27, 0x31], SIZES + [2048], 0),
    b'g9154ea4': (3, 0xA0000930, [0x00, 0x01, 0x26, 0x27, 0x31], SIZES, 0x0F1C),
}


def reg(bank, n):
    return 0x1F000000 + bank * 0x200 + n * 4


# registers whose reset value steers a branch or is a status, left at 0
KEEP = {BOND, BIST, reg(0x1012, 0x77), reg(0x1010, 0x33), reg(0x1032, 0x5D), RESUME,
        CHIP_REV, MIU_IDLE, reg(0x1022, 0x05), reg(0x1022, 0x10)}
RD_SKEW = range(reg(0x1010, 0x50), reg(0x1010, 0x58))
WR_FINE = [reg(0x1010, n) for n in (0x68, 0x69, 0x6A, 0x6B, 0x6C,
                                    0x70, 0x71, 0x72, 0x73, 0x74)]
WR_TABLE = [reg(0x1010, 0x17)] + WR_FINE
IT_BITS = 0x0600FC00
# byte lane: fine step register, coarse step's bit in 1010.17
WR_LANES = ((0x68, 0), (0x70, 8), (0x72, 4), (0x6A, 12))


def randomise(a):
    return a not in KEEP and not EFUSE <= a < EFUSE + 0x200 and \
        a & ~0x1FF != UART and not TIMER <= a < TIMER + 8


def in_it_block(d, at):
    for o in range(at - 2, max(at - 18, -2), -2):
        v = struct.unpack_from('<H', d, o)[0]
        if v & 0xFF00 != 0xBF00 or not v & 0xF:
            continue
        o += 2
        for _ in range(5 - (v & -v & 0xF).bit_length()):
            if o == at:
                return True
            o += 4 if struct.unpack_from('<H', d, o)[0] >> 11 >= 0x1D else 2
    return False


class Eyes:
    """Per-bit pass windows, in phase steps, for read and write training."""

    def __init__(self, rng=None, phases=40):
        r = rng or random.Random(0)
        self.phases = phases
        self.rd, self.wr = [], []
        base_r, base_w = r.randint(8, 12), r.randint(3, 5)
        for _ in range(32):
            lo = base_r + r.randint(-3, 3)
            self.rd.append((lo, lo + r.randint(8, 16)))
            lo = base_w + r.randint(-1, 1)
            self.wr.append((lo, lo + r.randint(3, 6)))

    @staticmethod
    def fails(win, step):
        return sum(1 << b for b, (lo, hi) in enumerate(win) if not lo <= step <= hi)


class Soc(Base):
    """silent: the DRAM answers only on a 16-bit bus ('wide') or after a second start ('late').

    whole: goes on after the DRAM, through the interrupt controller to the last register.
    """
    CPSR = 0x1D3

    def __init__(self, image, bond=0, eyes=None, efuse=None, resume=False, rev=0, silent=None,
                 whole=False, **kw):
        self.whole = whole
        self.silent, self.starts = silent, 0
        self.bond, self.eyes, self.efuse = bond, eyes, efuse
        self.resume, self.rev = resume, rev
        self.code, self.bus = image, False
        super().__init__(image, **kw)

    def setup(self):
        self.u.mem_map(DRAM + 0x20000000, 0x60000000)
        self.poke(BOND, self.bond)
        self.poke(reg(0x1032, 0x5D), 1)
        for i, v in enumerate(self.efuse or []):
            self.poke(EFUSE + 4 * i, v)
        self.poke(RESUME, 0xBABE if self.resume else 0)
        self.poke(CHIP_REV, self.rev << 8)
        if self.eyes:
            self.poke(reg(0x1010, 0x33), self.eyes.phases)
        self.h_high = self.u.hook_add(UC_HOOK_MEM_WRITE, self.dram_wr, begin=DRAM + 0x20000000,
                                      end=DRAM + RAM_SPAN - 1)

    def gic(self, u, kind, a, size, v, _d):
        if not self.whole:
            self.done('GIC')
        elif kind == UC_MEM_WRITE:
            self.log.append(('W', size, a, v & 0xFFFFFFFF))

    def answers(self):
        if self.silent == 'wide':
            return not self.peek(reg(0x1012, 0x01)) & 4
        return self.silent != 'late' or self.starts > 1

    def dram_wr(self, u, _t, a, size, v, _d):
        if not self.answers():
            self.after(a, 0xDEADBEEF)
            return
        if self.dram_mb << 20 >= RAM_SPAN:
            return
        off = (a - DRAM) % (self.dram_mb << 20)
        b = (v & ((1 << 8 * size) - 1)).to_bytes(size, 'little')
        for m in range(off, RAM_SPAN, self.dram_mb << 20):
            if DRAM + m != a:
                u.mem_write(DRAM + m, b)

    def step(self, a):
        """Unicorn 2.1 leaves the IT state set after a block that has a register access."""
        if self.bus and not in_it_block(self.code, a - IMI):
            self.bus = False
            flags = self.u.reg_read(UC_ARM_REG_CPSR)
            if flags & IT_BITS:
                self.u.reg_write(UC_ARM_REG_CPSR, flags & ~IT_BITS)
                self.u.reg_write(UC_ARM_REG_PC, a | 1)
                return
        super().step(a)

    def on_read(self, _a, _size):
        self.bus = True

    def on_write(self, a, size, v):
        self.bus = True
        if a == reg(0x1012, 0x00) and v == 0:
            self.starts += 1
        if a == BIST and v & 1:
            self.bist(v)
        elif a == MIU_IDLE and v & 0x30:
            self.after(a, v | 0x40)
        elif a == MIU_IDLE and v & 1 and self.dram_mb == 2048:
            self.u.mem_write(REMAPPED, b'\x55' * 4)
        elif a == TRAINED and v & 0x800 and self.stop_at is None and not self.whole:
            self.done('trained')
        elif a == LAST and v == 3 and self.whole:
            self.done('ready')

    def bist(self, v):
        fail = 0
        if self.eyes and v & 0x80:
            if self.peek(reg(0x1010, 0x48)) & 1:
                for n, (fine, coarse) in enumerate(WR_LANES):
                    step = 2 * (self.peek(reg(0x1010, 0x17)) >> coarse & 0xF) + \
                        (self.peek(reg(0x1010, fine)) & 0xF)
                    fail |= Eyes.fails(self.eyes.wr, step) & 0xFF << 8 * n
            else:
                fail = Eyes.fails(self.eyes.rd, self.peek(reg(0x1010, 0x36)) & 0xFF)
            fail = fail >> 16 if self.peek(reg(0x1012, 0x73)) == 0x3001 else fail & 0xFFFF
        self.poke(reg(0x1012, 0x77), fail)
        self.after(BIST, v | 0x8000)


def probe():
    return dict(eyes=Eyes(), efuse=[0xFFFF if i not in (0x2E, 0x2F) else 0
                                    for i in range(0x60)], dram_mb=1024)


def scenario(bond, seed, rmw, sizes=tuple(SIZES), group_b=False):
    r = random.Random(bond << 16 | seed)
    if seed == 0:
        return dict(eyes=Eyes(r), dram_mb=1024)
    fuses = [r.getrandbits(16) for _ in range(0x60)]
    fuses[0x2E] &= ~3
    if not group_b:         # where the vendor has code_msb_bug, for tools without tolerated()
        fuses[0x55] &= 0x7FFF
    return dict(eyes=Eyes(r, phases=r.randint(30, 80)), dram_mb=r.choice(sizes),
                efuse=fuses, regs={a: r.getrandbits(16) for a in sorted(rmw)})


def whole_scenario(bond, seed, accepted=0x0F1C):
    """Fused-off blocks the vendor accepts, both chip revisions with and without a GIC set-up."""
    r = random.Random(bond << 16 | seed)
    fuses = [0] * 0x60
    where = r.choice((0x26, 0x2C))
    fuses[0x2E] = 3 if where == 0x2C else r.randint(1, 2)
    fuses[0x2F] = r.randint(1, 2)
    fuses[where] = r.getrandbits(16) & accepted
    return dict(eyes=Eyes(r), dram_mb=1024, efuse=fuses, rev=seed & 1, whole=True,
                regs={reg(0x0038, 0x70): r.choice((0x02, 0x20))},
                limit=8_000_000)


def stress_scenario(seed):
    r = random.Random(seed)
    e = Eyes(r, phases=r.randint(20, 127))

    def win(first, width):
        lo = r.randint(0, first)
        return lo, lo + r.randint(0, width)

    if seed % 3 == 0:
        e.rd = [win(60, 50) for _ in range(32)]
    elif seed % 3 == 1:
        e.wr = [win(9, 8) for _ in range(32)]
    else:
        e.wr = []
        for _ in range(4):
            late = r.randint(5, 12)
            c = [r.randint(max(1, late - 6), late) for _ in range(8)]
            c[r.randrange(8)] = late
            e.wr += [(x - 1, x + 1) for x in c]
        if seed % 6 == 5:
            e.wr = [(max(1, x), x + 2) for x in (r.randint(4, 7) for _ in range(32))]
    if seed % 7 == 0:
        e.rd[3] = (200, 201)
    if seed % 11 == 0:
        e.wr[9] = (20, 21)
    return dict(eyes=e, dram_mb=1024)


def code_msb_bug(ev, eo, i):
    """Step code 2 of 1010.2d: the vendor clears bit 7 of 1010.6f where bit 3 is meant."""
    a, b = ev[i], eo[i]
    if i < 3 or a[:3] != b[:3] or a[2] != reg(0x1010, 0x6F) or \
            [x[2] for x in ev[i - 3:i]] != [reg(0x1010, n) for n in (0x2D, 0x6F, 0x2D)]:
        return False
    old = ev[i - 2][3]
    return any(a[3] == old & ~0x80 | m and b[3] == old & ~8 | m for m in (0, 8))


def skew_overflow(a, b, uart):
    """A read skew above 15 runs into the next bit's field; ours is held at 15."""
    return a[:3] == b[:3] and a[2] in RD_SKEW and 'over 15' in uart


def fine_wrap(a, b):
    """A fine step below the coarse one is negative: its sign bits fill all fields above."""
    if a[:3] != b[:3] or a[2] not in WR_FINE:
        return False
    negative = False
    for n in range(0, 16, 4):
        x, y = a[3] >> n & 0xF, b[3] >> n & 0xF
        if not negative and x != y:
            if y or x < 8:
                return False
            negative = True
        elif negative and x != 0xF:
            return False
    return True


def gave_up(ev, eo, i):
    """On a failed write training the vendor keeps the sweep's last step, ours the table."""
    n = len(WR_TABLE)
    if len(eo) != len(ev) + n or ev[i:] != eo[i + n:]:
        return False
    before = {}
    for x in eo[:next(k for k, x in enumerate(eo) if x[2] == BIST and x[3] & 0x90 == 0x80)]:
        before[x[2]] = x[3]
    return [x[2:] for x in eo[i:i + n]] == [(a, before[a]) for a in WR_TABLE]


# ga0090c8's interrupt controller set-up is used for all sets: g30af48a has none, g9154ea4
# has another one
OWN_GIC = (0, 1)


def left_out(x, nr):
    """ga0090c8 also sends SPI NAND commands to any flash before it looks at the strap."""
    return x[0] == 'W' and ((x[2] - 0x1F000000) >> 9 in (0x0016, 0x1004) or
                            nr not in OWN_GIC and x[2] >> 24 == 0x16)


def tolerated(ev, eo, uart):
    """The place of every difference is one where the vendor is known to be wrong."""
    for i, (a, b) in enumerate(zip(ev, eo)):
        if a == b or code_msb_bug(ev, eo, i) or skew_overflow(a, b, uart) or fine_wrap(a, b):
            continue
        return 'fail\r' in uart and gave_up(ev, eo, i)
    return len(ev) == len(eo)


def extra_checks(vendor, ours, sym):
    v, o, bad = Soc(vendor), Soc(ours), 0
    for code in range(32):
        for delta in (-6, -4, -2, 0, 2, 4, 6):
            if v.call(VENDOR_STEP, code, delta) != o.call(sym['step_code'], code, delta):
                print('step_code(%d, %d) differs' % (code, delta))
                bad += 1
    return bad

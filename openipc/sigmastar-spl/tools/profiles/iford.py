"""iford (SSC029A DDR4 and LPDDR4X, SSC029B and SSC029C DDR3): registers, DRAM and flash."""
import random
import struct

from unicorn import UC_HOOK_CODE, UC_HOOK_INSN_INVALID, UcError
from unicorn.arm_const import UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_SP

from board import Board, Nor
from emu import DRAM, IMI, RIU, UART, reg
from emu import Soc as Base

BOND = reg(0x101E, 0x48)
STRAP = reg(0x0038, 0x70)
FSP, QSPI, BDMA = reg(0x100D, 0), reg(0x100E, 0), reg(0x1002, 0)
ENGINES = (reg(0x1668, 0), reg(0x1669, 0), reg(0x166B, 0))
MR = reg(0x1613, 0)
ENTRY = IMI + 0x20
STACK = 0xA00155E0
W25Q128 = b'\xef\x40\x18'


class Dram:
    """What the test engines find: a window for each DQ bit in both directions.

    noise: the results are random and depend only on how many tests came before.
    """

    def __init__(self, seed=0, noise=0, wide=True):
        r = self.r = random.Random(seed)
        self.noise, self.runs = noise, 0
        self.lock = [r.randrange(0x18, 0x60) for _ in range(2)] if seed else [0x30, 0x30]
        self.jitter = r.randrange(3) if seed else 0
        low = 14 if wide else 3
        self.read = [(r.randrange(-6, 7), r.randrange(low, 24)) for _ in range(32)]
        self.write = [(r.randrange(-6, 7), r.randrange(low, 24)) for _ in range(32)]

    def failed(self, soc):
        self.runs += 1
        if self.noise:
            kind = self.r.random()
            if kind < self.noise:
                return self.r.choice([0, 0xFFFFFFFF, self.r.getrandbits(32),
                                      1 << self.r.randrange(32), 0xFF << 8 * self.r.randrange(4)])
            return 0
        return self.window(soc)

    def window(self, soc):
        if not hasattr(self, 'home'):
            self.home = self.at(soc)
        now, bad = self.at(soc), 0
        for i in range(32):
            for side, eyes in ((0, self.read), (1, self.write)):
                centre, half = eyes[i]
                if abs(now[side][i] - self.home[side][i] - centre) > half:
                    bad |= 1 << i
        return bad

    @staticmethod
    def at(soc):
        def byte(bank, n, i):
            v = soc.peek(reg(bank, n + i // 2))
            return v >> 8 * (i % 2) & 0xFF
        lock = soc.dram.lock[1]
        rd, wr = [], []
        for i in range(32):
            lane, bit = i >> 3 & 1, i & 15
            half = i >> 4
            slot = half * 18 + bit
            rd.append((soc.peek(reg(0x1647, 0x50 + half * 2 + lane)) & 0x1FF) -
                      byte(0x1648, 0x1A, slot))
            v = byte(0x1648, 0x00, slot)
            v = v - 0x80 + (lock >> 1) if v & 0x80 else v
            coarse = soc.peek(reg(0x1648, 0x17)) >> 4 * (half * 2 + lane) & 0xF
            wr.append(v + lock * coarse)
        return rd, wr


class Ddr4(Dram):
    """The write window is narrower the further the DRAM's reference voltage is from the best one."""

    def __init__(self, seed=0, noise=0, wide=True):
        super().__init__(seed, noise, wide)
        r = random.Random(seed + 1000)
        self.vref, self.best = None, r.randrange(0x4A)
        self.slope = r.choice([2, 4, 8])

    def window(self, soc):
        now = self.at(soc)
        if not hasattr(self, 'home'):
            self.home = now
            # reads work from the reset value up to where the training starts
            for i in range(16):
                lane = i >> 3
                gate = field(soc, 0x1647, 0x4A, lane, 8)
                start = (128 - gate if gate & 0x80 else gate) + (self.lock[0] >> 1)
                off = start - (soc.peek(reg(0x1647, 0x50 + lane)) & 0x1FF)
                now[0][i] += off // 2
                self.read[i] = self.read[i][0], self.read[i][1] + abs(off) // 2
            return 0
        less, bad = 0, 0
        if self.vref is not None:
            volts = (self.vref & 0x3F) + (0 if self.vref & 0x40 else 0x17)
            less = abs(volts - self.best) // self.slope - 6
        for i in range(16):     # nothing is wired to the upper half
            for side, eyes, cut in ((0, self.read, 0), (1, self.write, less)):
                centre, half = eyes[i]
                if abs(now[side][i] - self.home[side][i] - centre) > half - cut:
                    bad |= 1 << i
        return bad


def field(soc, bank, n, i, bits):
    """Field i of a row of equal ones that starts at register n."""
    each = 16 // bits
    return soc.peek(reg(bank, n + i // each)) >> bits * (i % each) & (1 << bits) - 1


class Lpddr4x(Dram):
    """Windows for commands, strobes and gates too; all depend on the reference voltages."""

    def __init__(self, seed=0, noise=0, wide=True):
        super().__init__(seed, noise, wide)
        r = self.r
        self.mr = {12: r.choice([0, r.randrange(0x33), 0x40 | r.randrange(0x33)]),
                   14: r.choice([0, r.randrange(0x33), 0x40 | r.randrange(0x33)])}
        ticks = 0x46F * r.randrange(80, 125) // 100 if r.random() < .9 else 0
        self.mr[18], self.mr[19] = ticks & 0xFF, ticks >> 8
        self.level = [r.randrange(2, 125), r.randrange(1, 31), r.randrange(1, 27)]
        self.best = [r.randrange(0x50) for _ in range(3)]
        low = 40 if wide else 8
        self.command = [(r.randrange(-9, 10), r.randrange(low, 90)) for _ in range(7)]
        self.strobe = [(r.randrange(-9, 10), r.randrange(low, 90)) for _ in range(4)]
        self.gate = [r.randrange(low, 160) for _ in range(4)]

    def above(self, soc):
        mode = soc.peek(reg(0x1647, 0x71))
        pair = soc.peek(reg(0x1647, 0x6A))
        i = {0x0A0B: 1, 0x0601: 2}.get(mode, 0)
        now = (soc.peek(reg(0x1647, 0x75)) >> 8 & 0x7F, pair >> 8 & 0x1F, pair & 0x1F)[i]
        return now > self.level[i]

    @staticmethod
    def volts(v):
        return (v & 0x3F) + (0x1E if v & 0x40 else 0)

    def places(self, soc):
        k = soc.dram.lock[1]

        def taps(v):
            return v - 0x80 + (k >> 1) if v & 0x80 else v
        rd, wr = self.at(soc)
        dqs = [taps(field(soc, 0x1648, 0x12, i, 8)) + k * field(soc, 0x1648, 0x16, i, 4)
               for i in range(4)]
        late = [soc.peek(reg(0x1649, 1 + b // 16)) >> b % 16 & 1
                for b in (15 + s + (3 if s >= 18 else 0) for s in
                          (i // 16 * 18 + i % 16 for i in range(32)))]
        wr = [w + k * late[i] - dqs[i // 8] for i, w in enumerate(wr)]
        ca = [taps(field(soc, 0x1648, 0x3D, i, 8)) +
              k * ((soc.peek(reg(0x1649, 0)) >> i & 1) + (soc.peek(reg(0x1648, 0x51)) & 7))
              for i in range(6)]
        ca.append(taps(soc.peek(reg(0x1648, 0x4B)) & 0xFF) +
                  k * (soc.peek(reg(0x1648, 0x50)) & 7))
        gate = [taps(field(soc, 0x1648, 0x39, i, 8)) + k * (
            (field(soc, 0x1648, 0x37, i, 4) & 7) + 4 * (field(soc, 0x1648, 0x35, i, 8) & 0x1F))
            for i in range(4)]
        return rd, wr, ca, dqs, gate

    def window(self, soc):
        now = self.places(soc)
        if not hasattr(self, 'home'):
            self.home = now
            # reads work from the reset value up to where the training starts
            for i in range(16):
                lane = i >> 3
                gate = field(soc, 0x1647, 0x4A, lane, 8)
                start = (128 - gate if gate & 0x80 else gate) + (self.lock[0] >> 1)
                off = start - (soc.peek(reg(0x1647, 0x50 + lane)) & 0x1FF)
                now[0][i] += off // 2
                self.read[i] = self.read[i][0], self.read[i][1] + abs(off) // 2
            return 0
        volts = (self.volts(self.mr[12]), self.volts(self.mr[14]),
                 soc.peek(reg(0x1649, 0x67)) >> 8 & 0x7F)
        lost = [min(abs(v - b) // 6, 6) for v, b in zip(volts, self.best)]
        bad = 0

        def out(kind, i, eye, less):
            return abs(now[kind][i] - self.home[kind][i] - eye[0]) > eye[1] - less
        for i in range(7):
            if out(2, i, self.command[i], lost[0]):
                return 0xFFFFFFFF
        for i in range(16):     # nothing is wired to the upper half
            if out(0, i, self.read[i], lost[2]) or out(1, i, self.write[i], lost[1]):
                bad |= 1 << i
        for i in range(2):
            if out(3, i, self.strobe[i], 0) or \
                    now[4][i] - self.home[4][i] > self.gate[i]:
                bad |= 0xFF << 8 * i
        return bad


class Soc(Base):
    """bist: results of the whole-memory fills, in turn: 'ok' or 'fail'."""
    CPSR = 0x1D3
    coproc = Board.coproc
    pushing = False

    def __init__(self, image, bond=0, dram=None, nor=None, rx=b'', strap=0x20, efuse=None,
                 bist=(), **kw):
        self.bond, self.dram, self.nor = bond, dram or Dram(), nor
        self.rx, self.strap, self.efuse = bytearray(rx), strap, efuse or {}
        self.results = list(bist)
        kw.setdefault('skip_delays', True)
        super().__init__(image, **kw)
        self.poke(STRAP, strap)
        self.poke(UART + 0x18, 3)

    def setup(self):
        self.u.mem_map(0x17000000, 0x1000)
        self.u.mem_map(0, 0x1000)
        for a, v in self.efuse.items():
            self.poke(a, v)
        self.poke(BOND, self.bond)
        self.poke(reg(0x1121, 0x38), 3)
        self.poke(reg(0x1022, 0x10), 0x1000)

    def gic(self, u, t, a, size, v, _d):
        if t == 17:
            self.log.append(('W', size, a, v & (1 << 8 * size) - 1))
        if a & 0xFFFFF == 0x40014:
            self.after(a, v & ~4 if t == 17 else self.peek(a) & ~4)

    def on_read(self, a, size):
        if a in (reg(0x1647, 0x33), reg(0x1648, 0x61)):
            i = a != reg(0x1647, 0x33)
            v = self.dram.lock[i]
            if self.dram.jitter:
                v += self.dram.r.choice([0, 0, self.dram.jitter, -self.dram.jitter, 0x200])
            self.poke(a, v & 0x3FF)
        elif a == MR + 0x54:
            self.poke(a, 3)
        elif a == MR + 0x48 and hasattr(self.dram, 'mr'):
            self.poke(a, self.dram.mr.get(self.peek(MR + 0x44) >> 8, 0))
        elif a == reg(0x1649, 0x0F) and hasattr(self.dram, 'mr'):
            self.poke(a, self.peek(a) & 0x7FFF | self.dram.above(self) << 15)

    def on_write(self, a, size, v):
        for e in ENGINES:
            if a == e + 0x140 and v & 1:
                self.engine(e, v)
            elif a == e + 0x140 and not v or a == e + 0x164 and not v & 0x18:
                self.after(e + 0x164, 0)
        if a == MR + 0x40 and v == 0x8010 and hasattr(self.dram, 'mr'):
            what = self.peek(MR + 0x44)
            if what >> 8 in (12, 14):
                self.dram.mr[what >> 8] = what & 0xFF
        if a == MR + 0x40 and v == 0x8010 and hasattr(self.dram, 'vref'):
            if self.peek(MR + 0x44) >> 12 == 0xD:
                self.dram.vref = self.peek(MR + 0x44) & 0x7F
        if self.nor:
            self.flash(a, v)

    def engine(self, e, v):
        def r(n):
            return self.peek(e + 4 * n)
        if v & 0xFF00 == 0xF00 and r(0x52) == 0x18:
            at = (r(0x57) | r(0x58) << 16) << 10
            n = (r(0x54) | r(0x55) << 16) << 4
            state = 4
            if n > 0x10 and self.results and self.results.pop(0) == 'fail':
                state = 5
            elif n <= 0x10:
                self.u.mem_write(DRAM + at % (self.dram_mb << 20),
                                 struct.pack('<H', r(0x56)) * (n // 2))
            self.after(e + 0x164, state)
            return
        bad = self.dram.failed(self)
        self.later += [(e + 0x164, 4 | (0x18 if bad else 0)), (e + 0x194, bad & 0xFFFF),
                       (e + 0x198, bad >> 16)]

    def flash(self, a, v):
        if a == QSPI + 0x28:
            if v & 1:
                self.nor.select(not v & 2)
        elif a == FSP + 0x1B4 and v & 1:
            self.transfer()
        elif a == FSP + 0x1BC:
            self.after(FSP + 0x1B8, 0)
        elif a == BDMA and v & 1:
            self.bdma()

    def transfer(self):
        auto = not self.peek(QSPI + 0x28) & 1
        if auto:
            self.nor.select(True)
        n, m = self.peek(FSP + 0x1A8) & 0xF, self.peek(FSP + 0x1AC) & 0xF
        for i in range(n):
            i = 0xC0 + i if i < 10 else 0xE0 + i - 10
            self.nor.tx.append(self.u.mem_read(FSP + 2 * i - (i & 1), 1)[0])
        if self.peek(FSP + 0x1E4) & 0x1000:
            self.poke(BDMA + 4, 0)
            self.pushing = auto
            return
        for i, b in enumerate(self.nor.shift_out(m) if m else b''):
            i += 0xCA
            self.u.mem_write(FSP + 2 * i - (i & 1), bytes([b]))
        if auto:
            self.nor.select(False)
        self.poke(FSP + 0x1B8, 1)

    def bdma(self):
        r = [self.peek(BDMA + 4 * i) for i in range(0x1C)]
        src, dst, n = r[4] | r[5] << 16, r[6] | r[7] << 16, r[8] | r[9] << 16
        at, room = (IMI, 0x0FFFFFFF) if r[3] & 0x2000 else (DRAM, 0x3FFFFFFF)
        src, dst = src & 0x0FFFFFFF, dst & room
        if r[2] & 0xFF == 0x35:
            a = self.nor.ear << 24 | src
            self.u.mem_write(at + dst, bytes(self.nor.data[a:a + n]).ljust(n, b'\xff'))
            self.nor.log.append((b'DMA', self.peek(QSPI + 0x1C8), src, n))
        elif r[2] & 0xFF in (0x40, 0x41):
            self.nor.tx += self.u.mem_read(at + src, n)
            if self.pushing:
                self.nor.select(False)
            self.poke(FSP + 0x1B8, 1)
        self.poke(BDMA + 4, 8)

    def rd(self, u, t, a, size, v, d):
        if a == UART + 0x28:
            self.poke(a, 0x60 | bool(self.rx))
            return
        if a == UART and self.rx:
            self.poke(a, self.rx.pop(0))
            return
        super().rd(u, t, a, size, v, d)

    def wr(self, u, t, a, size, v, d):
        super().wr(u, t, a, size, v, d)
        if a == UART and self.uart.endswith(b'[HALT]'):
            self.done('halt')

    def boot(self, entry=ENTRY, stops=(), marks=(), limit=60_000_000, light=None):
        """light: from this address on only the bus is watched, not every instruction."""
        u, marks = self.u, dict(marks)

        def code(_u, a, _size, _d):
            if a == light:
                u.emu_stop()
                return
            if a in marks:
                self.log.append(('L', 0, 0, marks[a]))
            self.step(a)

        def stop(_u, a, _size, name):
            self.done(name)
        for a, name in dict(stops).items():
            u.hook_add(UC_HOOK_CODE, stop, name, begin=a, end=a)
        u.hook_add(UC_HOOK_INSN_INVALID, self.coproc)
        watch = u.hook_add(UC_HOOK_CODE, code, begin=IMI, end=IMI + 0x3FFFF)
        u.reg_write(UC_ARM_REG_CPSR, self.CPSR)
        u.reg_write(UC_ARM_REG_SP, STACK)
        u.reg_write(UC_ARM_REG_LR, IMI + 0x3F000)
        try:
            u.emu_start(entry, 0xFFFFFFFE, count=limit)
            if light and not self.err and u.reg_read(UC_ARM_REG_PC) & ~1 == light:
                u.hook_del(watch)
                u.hook_del(self.h_dram)
                thumb = u.reg_read(UC_ARM_REG_CPSR) >> 5 & 1
                u.emu_start(light | thumb, 0xFFFFFFFE, count=10 * limit)
        except UcError as e:
            self.err = '%s at pc %08x' % (e, u.reg_read(UC_ARM_REG_PC))
        self.err = self.err or 'count, pc %08x' % u.reg_read(UC_ARM_REG_PC)
        return self


def chip(image, ident=W25Q128, size=0x1000000):
    return Nor(image.ljust(size, b'\xff'), ident + bytes([0x40]) * (16 - len(ident)))

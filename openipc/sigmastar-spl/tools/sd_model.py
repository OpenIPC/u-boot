#!/usr/bin/env python3
"""A SD card or eMMC behind SigmaStar's FCIE host, for Unicorn.

Bench runs any piece of code (a vendor IPL_CUST, our loader) with the card attached and logs
register writes, card commands and the time between them. Time comes from the code's own
timer reads: the ARM counter or the 12 MHz PIU timer.
"""
import ctypes
import mmap
import struct

from unicorn import (UC_ARCH_ARM, UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE,
                     UC_MODE_ARM, UC_PROT_ALL, Uc, UcError)
from unicorn.arm_const import (UC_ARM_REG_C1_C0_2, UC_ARM_REG_CPSR, UC_ARM_REG_FPEXC,
                               UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                               UC_ARM_REG_SP, UC_CPU_ARM_MAX)

RIU, DRAM, IMI = 0x1F000000, 0x20000000, 0xA0000000
UART = 0x1F221000
SECTOR = 512
NONE, SHORT, LONG = 0, 1, 2
ILLEGAL = 1 << 22


def bank(b, n):
    return RIU + b * 0x200 + n * 4


def name(a):
    o = a - RIU
    return '%04x.%02x%s' % (o >> 9, (o & 0x1FF) >> 2, '+%d' % (o & 3) if o & 3 else '')


class Card:
    """kind: sdhc, sdsc, sdv1 (no CMD8) or mmc. boot: the eMMC's boot partition."""

    def __init__(self, data, kind='sdhc', boot=None, busy=3, wide=True, bad=(), dead_after=None,
                 boot_mode=True, mute=()):
        self.data, self.kind, self.boot, self.busy = data, kind, boot, busy
        self.wide, self.bad, self.dead_after = wide, dict(bad), dead_after
        self.boot_mode, self.mute = boot_mode, set(mute)
        self.log, self.faults, self.commands = [], [], 0
        self.reset()

    def reset(self):
        self.state, self.app, self.rca, self.width = 'idle', False, 0, 1
        self.left, self.v2, self.part, self.blocks = self.busy, False, 0, 0
        self.stream = None

    def fault(self, what):
        self.faults.append(what)

    @property
    def mmc(self):
        return self.kind == 'mmc'

    def ext_csd(self):
        e = bytearray(512)
        e[0xD4:0xD8] = struct.pack('<I', len(self.data) // SECTOR)
        e[0xC4], e[0xB3], e[0xE2], e[0xC0] = 0x57, 0x08 | self.part, len(self.boot or b'') >> 17, 8
        e[0xA6], e[0xE4] = 4, 1
        return bytes(e)

    def r1(self, extra=0):
        n = {'idle': 0, 'ready': 1, 'ident': 2, 'stby': 3, 'tran': 4, 'data': 5}[self.state]
        return SHORT, n << 9 | 0x100 | (0x20 if self.app else 0) | extra

    def read_at(self, arg, many):
        src = self.boot if self.part else self.data
        block = arg if self.kind == 'sdhc' or self.mmc else arg // SECTOR
        if self.kind in ('sdsc', 'sdv1') and arg % SECTOR:
            self.fault('byte address %x' % arg)
        if block * SECTOR >= len(src):
            return self.r1(1 << 31)
        r = self.r1()
        self.state = 'data' if many else 'tran'
        self.stream = [src, block * SECTOR]
        return r

    def command(self, idx, arg):
        self.commands += 1
        app, self.app = self.app, False
        self.log.append(('A' if app else 'C', idx, arg))
        if idx in self.mute or self.dead_after is not None and self.commands > self.dead_after:
            return None
        self.stream = None
        if idx == 0:
            self.reset()
            if self.mmc and arg == 0xFFFFFFFA and self.boot is not None and self.boot_mode:
                self.stream = [self.boot, 0]
            return NONE, 0
        sd = not self.mmc
        if app:
            if idx == 41 and sd and self.state == 'idle':
                hcs = arg >> 30 & 1
                if not arg & 0x1F8000:
                    self.fault('ACMD41 with no voltage')
                self.left -= 1
                if self.left > 0 or (self.kind == 'sdhc' and not hcs):
                    return SHORT, 0x00FF8000
                self.state = 'ready'
                return SHORT, 0x80FF8000 | (self.kind == 'sdhc') << 30
            if self.state != 'tran':
                self.fault('ACMD%d in %s' % (idx, self.state))
                return None
            if idx == 6:
                self.width = 4 if arg == 2 else 1
                if self.width == 4 and not self.wide:
                    self.fault('4 bits on a 1-bit card')
                return self.r1()
            if idx == 51:
                self.stream = [bytes([2, 5 if self.wide else 1, 0x80, 0, 0, 0, 0, 0]), 0]
                return self.r1()
            self.fault('ACMD%d' % idx)
            return None
        if idx == 8 and sd and self.state == 'idle':
            if self.kind == 'sdv1':
                return None
            self.v2 = True
            return SHORT, arg & 0xFFF
        if idx == 55 and sd:
            if self.state in ('idle',) and arg:
                return None
            if self.state != 'idle' and arg >> 16 != self.rca:
                return None
            self.app = True
            return self.r1()
        if idx == 1 and self.mmc and self.state == 'idle':
            self.left -= 1
            if self.left > 0:
                return SHORT, 0x00FF8080
            self.state = 'ready'
            return SHORT, 0xC0FF8080
        if idx == 2 and self.state == 'ready':
            self.state = 'ident'
            return LONG, bytes(range(0x10, 0x20))
        if idx == 3 and self.state == 'ident':
            self.state = 'stby'
            if self.mmc:
                self.rca = arg >> 16
                return self.r1()
            self.rca = 0x4567
            return SHORT, self.rca << 16 | 0x500
        if idx == 9 and self.state == 'stby' and arg >> 16 == self.rca:
            return LONG, bytes.fromhex('d04e00320f5903ffffffffef8a4040a7')
        if idx == 7 and arg >> 16 == self.rca:
            r = self.r1()
            self.state = 'tran'
            return r
        if idx == 13 and arg >> 16 == self.rca:
            return self.r1()
        if idx == 12 and self.state in ('data', 'tran'):
            if self.state == 'tran':
                self.fault('CMD12 with no transfer')
            r = self.r1()
            self.state = 'tran'
            return r
        if self.state == 'tran':
            if idx == 16:
                return self.r1(0 if arg == SECTOR else 1 << 29)
            if idx in (17, 18):
                return self.read_at(arg, idx == 18)
            if self.mmc and idx == 8:
                self.stream = [self.ext_csd(), 0]
                return self.r1()
            if self.mmc and idx == 6:
                mode, index, value = arg >> 24 & 3, arg >> 16 & 0xFF, arg >> 8 & 0xFF
                if index == 0xB3 and mode in (1, 2):
                    self.part = self.part | value & 7 if mode == 1 else self.part & ~value & 7
                elif index == 0xB7 and mode == 3:
                    self.width = {0: 1, 1: 4, 2: 8}[value]
                else:
                    self.fault('switch %08x' % arg)
                return self.r1()
        self.fault('%s%d(%08x) in %s' % ('CMD', idx, arg, self.state))
        return None

    def transfer(self, n, size):
        """Up to n blocks, and the error that ends them."""
        src, at = self.stream
        out = bytes(src[at:at + n * size])
        for i in range(n):
            k = (at // SECTOR + i) if size == SECTOR else -1
            if self.bad.get(k, 0) > 0:
                self.bad[k] -= 1
                return out[:i * size], 1
        self.stream = None
        return out.ljust(n * size, b'\0'), 0 if len(out) == n * size else 0x20


class Bench:
    """regs: reset values. host: the FCIE's bank. stop: {address: name}."""
    TICK_HZ = 6_000_000

    def __init__(self, image, base, card=None, host=0x1413, regs=None, stop=None, detect=None,
                 dram_mb=128, power=None, limit=400_000_000, need=()):
        self.card, self.host, self.stops = card, bank(host, 0), dict(stop or {})
        self.log, self.uart, self.err, self.us = [], bytearray(), None, 0.0
        self.quiet, self.limit, self.base, self.need = 0, limit, base, list(need)
        self.live, self.powered = {0x00: 0, 0x30: 0, 0x34: 0}, not need
        self.detect = detect
        u = self.u = Uc(UC_ARCH_ARM, UC_MODE_ARM, UC_CPU_ARM_MAX)
        u.mem_map(IMI, 0x40000)
        u.mem_map(RIU, 0x400000)
        self.dram = mmap.mmap(-1, dram_mb << 20)
        at = ctypes.addressof(ctypes.c_char.from_buffer(self.dram))
        for a in (DRAM, 0x40000000):
            u.mem_map_ptr(a, dram_mb << 20, UC_PROT_ALL, at)
        for a, n in ((0x14000000, 0x1000000), (0x16000000, 0x100000)):
            u.mem_map(a, n)
        u.mem_map(0x17000000, 0x100000)
        u.mem_write(base, image)
        for a in range(0, 0x200, 4):
            self.poke(UART + a, 0x60)
        self.poke(UART + 0x38, 0)
        for a, v in (regs or {}).items():
            self.poke(a, v)
        u.hook_add(UC_HOOK_MEM_READ, self.rd, begin=RIU, end=RIU + 0x3FFFFF)
        u.hook_add(UC_HOOK_MEM_WRITE, self.wr, begin=RIU, end=RIU + 0x3FFFFF)
        for o in range(0, len(image) - 3, 2):
            h, l = struct.unpack_from('<HH', image, o)
            if h & 0xFFF0 == 0xEC50 and l & 0x0FFF in (0x0F0E, 0x0F1E) or \
                    o % 4 == 0 and l & 0xFFF0 == 0xEC50 and h & 0x0FFF in (0x0F0E, 0x0F1E):
                u.hook_add(UC_HOOK_CODE, self.counter, begin=base + o, end=base + o)
            elif h >> 8 == 0xBF and h & 0xF:
                self.after_it(image, base, o, 4 - (h & -h).bit_length() + 1)
        for a in self.stops:
            u.hook_add(UC_HOOK_CODE, self.halted, begin=a, end=a)

    def after_it(self, image, base, o, n):
        """Unicorn leaves IT state behind after a memory hook in an IT block: clear it."""
        o += 2
        for _ in range(n):
            o += 4 if o + 2 <= len(image) and \
                struct.unpack_from('<H', image, o)[0] >> 11 >= 0x1D else 2

        def clear(u, _a, _s, _d):
            c = u.reg_read(UC_ARM_REG_CPSR)
            if c & 0x0600FC00:
                u.reg_write(UC_ARM_REG_CPSR, c & ~0x0600FC00)
        self.u.hook_add(UC_HOOK_CODE, clear, begin=base + o, end=base + o)

    def poke(self, a, v):
        self.u.mem_write(a, struct.pack('<H', v & 0xFFFF))

    def peek(self, a):
        return struct.unpack('<H', self.u.mem_read(a, 2))[0]

    def halted(self, u, a, _s, _d):
        self.err = self.stops[a]
        u.emu_stop()

    def tick(self):
        self.quiet += 1
        self.us += 0.25 + self.quiet / 24
        return int(self.us * self.TICK_HZ / 1e6)

    def counter(self, u, a, _s, _d):
        thumb = u.reg_read(UC_ARM_REG_CPSR) >> 5 & 1
        h, l = struct.unpack('<HH', u.mem_read(a, 4))
        lo, hi = (l >> 12, h & 0xF) if thumb else (h >> 12, l & 0xF)
        t = self.tick()
        u.reg_write(UC_ARM_REG_R0 + lo, t & 0xFFFFFFFF)
        u.reg_write(UC_ARM_REG_R0 + hi, t >> 32)
        u.reg_write(UC_ARM_REG_PC, a + 4 | thumb)

    def rd(self, u, _t, a, size, _v, _d):
        if 0x1F006050 <= a < 0x1F006058:
            if a < 0x1F006054:
                self.tick()
            t = int(self.us * 12)
            self.poke(0x1F006050, t)
            self.poke(0x1F006054, t >> 16)
            return
        if self.detect and a & ~3 == self.detect[0]:
            v, m = self.peek(a & ~3), self.detect[1]
            self.poke(a & ~3, v & ~m if self.card else v | m)
        if a & ~3 == bank(0x1022, 0x10):
            self.poke(a & ~3, 0x1000)
        r = (a & ~3) - self.host
        if r == 0xFC:
            # bits the vendor does not wait for never come right
            self.poke(a, self.peek(a) & ~0x1E | (
                0x1E & ~self.busy if (self.peek(a) & 1) != self.stuck else self.busy))
        elif r in self.live:
            self.poke(self.host + r, self.live[r] | (0xF00 if r == 0x34 else 0))

    def wr(self, u, _t, a, size, v, _d):
        v &= (1 << 8 * size) - 1
        if a == UART:
            self.uart.append(v & 0xFF)
            return
        if a & ~0x1FF == UART or 0x1F006040 <= a < 0x1F006060:
            return
        self.quiet = 0
        self.log.append((self.us, 'W', a, v, size))
        old = self.peek(a & ~3) if a & 3 < 2 else 0
        r = (a & ~3) - self.host
        if 0 <= r < 0x200:
            self.port(r, v << 8 * (a & 1), old, a, size)
        if self.need and not self.powered:
            now = {a: v}
            self.powered = all((now.get(x, self.peek(x)) & m) == w for x, m, w in self.need)

    def port(self, r, v, old, a, size):
        """Registers that do not read back as written live in self.live."""
        if self.turned is not None and not self.stuck and self.us - self.turned > 10000:
            self.log.append((self.us, 'E', 'slow reset', 0, 0))
        self.turned = self.us if r == 0xFC else None
        if r in (0x00, 0x34):
            self.live[r] &= ~v
        elif r == 0x30:
            if size == 1:
                v |= self.live[r] & (0xFF if a & 1 else 0xFF00)
            self.live[r] = v & ~0x40
            if v & 0x40:
                self.job(v)
        elif r == 0xFC and not v & 1:
            self.live[0x00] = self.live[0x34] = 0

    def job(self, ctl):
        reg = lambda n: self.peek(self.host + 4 * n)
        event, status = self.live[0x00], self.live[0x34]
        if not reg(0x3F) & 1:
            self.log.append((self.us, 'E', 'job in reset', 0, 0))
            return
        stream = None
        if ctl & 4:
            f = b''.join(struct.pack('<H', reg(0x20 + i)) for i in range(3))
            idx, arg = f[0] & 0x3F, int.from_bytes(f[1:5], 'big')
            self.log.append((self.us, 'C', idx, arg, reg(0xB)))
            r = self.card.command(idx, arg) if self.card and self.powered and reg(0xB) & 1 \
                else None
            event |= 2
            if r is None or ctl & 2 and r[0] == NONE:
                if ctl & 2:
                    status |= 8
                    event |= 4
            elif r[0] == LONG:
                self.fifo(b'\x3f' + r[1][:15])
            elif r[0] == SHORT:
                if reg(0xA) & 0xFF != 5 or not ctl & 2 or ctl & 1:
                    self.log.append((self.us, 'E', 'response set-up', 0, 0))
                self.fifo(bytes([idx]) + struct.pack('>I', r[1]))
                if idx in (41, 1):
                    status |= 0x10
        if ctl & 8 and not status & 0xF:
            n, size = reg(8), reg(9)
            c = self.card
            if c and c.stream:
                if c.mmc and c.stream[0] is c.boot and c.state == 'idle':
                    c.width = 1 if self.boot_width is None else self.boot_width
                want = {0: 1, 2: 4, 4: 8}[reg(0xB) & 6]
                if want != c.width:
                    self.log.append((self.us, 'E', 'bus width', want, c.width))
                    status |= 1
                    event |= 7
                else:
                    if reg(5) | reg(6) << 16 != n * size:
                        self.log.append((self.us, 'E', 'DMA length', n, size))
                    d, e = c.transfer(n, size)
                    to = reg(3) | reg(4) << 16
                    if not reg(0x37) & 4:
                        self.u.mem_write(DRAM + to, d)
                    elif to + len(d) <= 0x40000:
                        self.u.mem_write(IMI + to, d)
                    status |= e
                    event |= 4 if e == 0x20 else 1 | (e and 4)
            else:
                status |= 0x20
                event |= 4
        self.live[0x00], self.live[0x34] = event, status

    boot_width = None
    busy, stuck, turned = 0xE, 0, None

    def fifo(self, b):
        b = b.ljust(16, b'\0')
        for i in range(8):
            self.poke(self.host + 0x80 + 4 * i, b[2 * i] | b[2 * i + 1] << 8)

    def run(self, entry=None, sp=IMI + 0x3F000, args=(), cpsr=0x1D3, back=None):
        self.u.reg_write(UC_ARM_REG_CPSR, cpsr)
        self.u.reg_write(UC_ARM_REG_SP, sp)
        self.u.reg_write(UC_ARM_REG_C1_C0_2, 0xF << 20)
        self.u.reg_write(UC_ARM_REG_FPEXC, 1 << 30)
        for i, v in enumerate(args):
            self.u.reg_write(UC_ARM_REG_R0 + i, v)
        end = 0xFFFFFFFE
        if back:
            self.u.reg_write(UC_ARM_REG_LR, back | 1)
            end = back
        try:
            self.u.emu_start(self.base if entry is None else entry, end, count=self.limit)
        except UcError as e:
            self.err = '%s at pc %08x' % (e, self.u.reg_read(UC_ARM_REG_PC))
        if not self.err:
            pc = self.u.reg_read(UC_ARM_REG_PC)
            self.err = 'back' if back and pc == back else 'count, pc %08x' % pc
        return self

    def show(self, first=None):
        last = 0
        for t, k, a, b, c in self.log[:first]:
            gap = '%9.1f' % (t - last) if t - last > 0.6 else ' ' * 9
            last = t
            print(gap, {'W': lambda: '%s = %0*x' % (name(a), 2 * c, b),
                        'C': lambda: '    CMD%d %08x mode %x' % (a, b, c),
                        'E': lambda: '!!! %s %s %s' % (a, b, c)}[k]())

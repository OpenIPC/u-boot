#!/usr/bin/env python3
"""The register model of emu.py with a SPI NOR, its controllers and a serial receiver behind it."""
import struct

from unicorn import UC_HOOK_CODE, UC_HOOK_INSN_INVALID, UcError
from unicorn.arm_const import UC_ARM_REG_CPSR, UC_ARM_REG_PC, UC_ARM_REG_R0

from emu import DRAM, IMI, RIU, UART
from profiles.infinity6c import Soc

FSP, QSPI, BDMA = RIU + 0x2C00, RIU + 0x2E00, RIU + 0x200400
AES = RIU + 0x224400
GIC = 0x16000000
READS = {0x03: 0, 0x0B: 1, 0x3B: 1, 0x6B: 1, 0xBB: 1, 0xEB: 3}


class Nor:
    """One chip: commands arrive as whole chip-select cycles."""

    def __init__(self, data, ident, sr=(0, 0, 0), ear=0):
        self.data, self.ident = bytearray(data), bytes(ident)
        self.sr, self.ear, self.wel, self.armed = list(sr), ear, False, False
        self.log, self.tx, self.out, self.cs = [], bytearray(), 0, False

    def select(self, low):
        if low and not self.cs:
            self.tx, self.out = bytearray(), 0
        elif not low and self.cs and self.tx:
            self.finish()
        self.cs = low

    def base(self):
        return self.ear << 24 | int.from_bytes(self.tx[1:4], 'big')

    def shift_out(self, n):
        c = self.tx[0]
        if c == 0x9F:
            src = self.ident
        elif c in (0x05, 0x35, 0x15):
            src = bytes([self.sr[{0x05: 0, 0x35: 1, 0x15: 2}[c]] | (self.wel << 1 if c == 5 else 0)])
        elif c == 0xC8:
            src = bytes([self.ear])
        elif c in READS:
            a = self.base() + self.out
            self.out += n
            return bytes(self.data[a % len(self.data):][:n]).ljust(n, b'\xff')
        else:
            src = b'\xff'
        r = bytes(src[(self.out + i) % len(src)] for i in range(n))
        self.out += n
        return r

    def finish(self):
        c, arg = self.tx[0], bytes(self.tx[1:])
        self.log.append((bytes(self.tx[:8]), len(self.tx), self.out))
        armed, self.armed = self.armed, c == 0x66
        if c == 0x06:
            self.wel = True
            return
        if c == 0x99 and armed:
            self.ear = 0
        if not self.wel:
            return
        if c == 0x01:
            for i, v in enumerate(arg[:2]):
                self.sr[i] = v
        elif c in (0x31, 0x11):
            self.sr[1 if c == 0x31 else 2] = arg[0]
        elif c == 0xC5:
            self.ear = arg[0]
        elif c in (0x20, 0xD8):
            n = 0x1000 if c == 0x20 else 0x10000
            a = self.base() // n * n
            self.data[a:a + n] = b'\xff' * n
        elif c in (0x02, 0x32, 0x38):
            a = self.base()
            for i, v in enumerate(arg[3:]):
                self.data[(a & ~0xFF) | (a + i & 0xFF)] &= v
        else:
            return
        self.wel = False


class Board(Soc):
    def __init__(self, image, nor=None, rx=b'', strap=0x10, uart_probe=False, iidr=0,
                 digest=None, rsa=None, marks=(), **kw):
        self.nor, self.rx, self.where, self.marks = nor, bytearray(rx), {}, dict(marks)
        self.digest, self.rsa, self.rsa_at = digest, rsa, 0
        super().__init__(image, **kw)
        self.u.mem_map(0x17000000, 0x1000)
        self.poke(0x1F0071C0, strap)
        self.poke(0x1F203F00, 0x20 if uart_probe else 0)
        self.u.mem_write(GIC + 0x40004, iidr.to_bytes(4, 'little'))
        self.u.mem_write(GIC + 4, (7).to_bytes(4, 'little'))
        self.poke(RIU + 0x204440, 0x1000)

    booting = False

    def gic(self, u, _t, a, size, v, _d):
        self.booting = True
        if _t == 17:
            self.log.append(('W', size, a, v & (1 << 8 * size) - 1))

    def rd(self, u, t, a, size, v, d):
        if a == UART + 0x28:
            self.poke(a, 0x60 | bool(self.rx and self.booting))
            return
        if a == UART and self.booting:
            self.poke(a, self.rx.pop(0) if self.rx else 0)
            return
        if a == AES + 0x3C and self.digest:
            self.poke(a, 1)
        if a == AES + 0xA4:
            self.poke(a, 2)
        if AES + 0x94 <= a < AES + 0x9C and self.rsa:
            w = int.from_bytes(self.rsa[4 * self.rsa_at:][:4], 'little')
            self.poke(a, w >> 16 if a >= AES + 0x98 else w & 0xFFFF)
        super().rd(u, t, a, size, v, d)

    def wr(self, u, t, a, size, v, d):
        super().wr(u, t, a, size, v, d)
        v &= (1 << 8 * size) - 1
        if a == AES + 0x88:
            self.rsa_at = v & 0x3F
        if a == AES + 0x20 and v & 1 and self.digest:
            for i in range(16):
                self.poke(AES + 0x40 + 4 * i, int.from_bytes(self.digest[2 * i:][:2], 'little'))
        if not self.nor:
            return
        if a == QSPI + 0x28:
            self.nor.select(not v & 2)
        elif a == FSP + 0x1B4 and v & 1:
            self.transfer()
        elif a == FSP + 0x1BC:
            self.poke(FSP + 0x1B8, 0)
        elif a == BDMA and v & 1:
            self.bdma()

    def transfer(self):
        n, m = self.peek(FSP + 0x1A8) & 0xF, self.peek(FSP + 0x1AC) & 0xF
        for i in range(n):
            i = 0xC0 + i if i < 10 else 0xE0 + i - 10
            self.nor.tx.append(self.u.mem_read(FSP + 2 * i - (i & 1), 1)[0])
        if self.peek(FSP + 0x1E4) & 0x1000:
            self.poke(BDMA + 4, 0)
            self.pushing = True
            return
        for i, b in enumerate(self.nor.shift_out(m) if m else b''):
            i += 0xCA
            self.u.mem_write(FSP + 2 * i - (i & 1), bytes([b]))
        self.poke(FSP + 0x1B8, 1)

    def bdma(self):
        reg = [self.peek(BDMA + 4 * i) for i in range(0x1C)]
        src, dst, n = reg[4] | reg[5] << 16, reg[6] | reg[7] << 16, reg[8] | reg[9] << 16
        dst &= 0x0FFFFFFF
        src &= 0x0FFFFFFF
        at = IMI if reg[3] & 0x2000 else DRAM
        if reg[2] & 0xFF == 0x35:
            a = self.nor.ear << 24 | src
            self.u.mem_write(at + dst, bytes(self.nor.data[a:a + n]).ljust(n, b'\xff'))
            self.nor.log.append((b'DMA', self.peek(QSPI + 0x1C8), src, n))
        elif reg[2] & 0xFF == 0x40:
            self.nor.tx += self.u.mem_read(at + src, n)
            self.poke(FSP + 0x1B8, 1)
        self.poke(BDMA + 4, 8)

    def coproc(self, u, _d):
        pc = u.reg_read(UC_ARM_REG_PC)
        thumb = u.reg_read(UC_ARM_REG_CPSR) >> 5 & 1
        w = struct.unpack('<HH' if thumb else '<I', u.mem_read(pc & ~1, 4))
        w = w[0] << 16 | w[1] if thumb else w[0]
        if w >> 24 & 0xF not in (0xC, 0xE) or w >> 8 & 0xF != 0xF:
            return False
        self.log.append(('C', 0, 0, w & 0x0FFF0FFF))
        rt = w >> 12 & 0xF
        if w >> 20 & 1 and rt < 13:
            u.reg_write(UC_ARM_REG_R0 + rt, 0)
        u.reg_write(UC_ARM_REG_PC, pc + 4 | thumb)
        return True

    def boot(self, stop, entry=IMI, limit=900_000_000):
        def code(u, a, size, _d):
            if self.booting:
                u.emu_stop()
                return
            self.step(a)
        self.h_code = self.u.hook_add(UC_HOOK_CODE, code, begin=IMI, end=IMI + 0x3FFFF)
        for a, name in {**{x: hex(x) for x in stop}, **self.marks}.items():
            self.u.hook_add(UC_HOOK_CODE, self.mark, name, begin=a, end=a)
        self.stops = set(stop)
        self.u.hook_add(UC_HOOK_INSN_INVALID, self.coproc)
        self.u.reg_write(UC_ARM_REG_CPSR, 0x1D6)
        try:
            self.u.emu_start(entry, 0xFFFFFFFE, count=limit)
            if self.booting and not self.err:
                self.u.hook_del(self.h_code)
                self.u.hook_del(self.h_dram)
                thumb = self.u.reg_read(UC_ARM_REG_CPSR) >> 5 & 1
                self.u.emu_start(self.u.reg_read(UC_ARM_REG_PC) | thumb, 0xFFFFFFFE, count=limit)
            if not self.err:
                self.err = 'count, pc %08x' % self.u.reg_read(UC_ARM_REG_PC)
        except UcError as e:
            self.err = '%s at pc %08x' % (e, self.u.reg_read(UC_ARM_REG_PC))
        return self

    def mark(self, u, a, _size, name):
        self.where.setdefault(name, len(self.log))
        if a in self.stops:
            self.done(name)

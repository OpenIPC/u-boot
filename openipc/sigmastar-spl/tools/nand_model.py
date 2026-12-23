#!/usr/bin/env python3
"""A SPI NAND, its bad blocks and its ECC failures behind the board model of board.py."""
import struct
import zlib

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.arm_const import UC_ARM_REG_CPSR

from board import BDMA, FSP, Board
from emu import DRAM, IMI, RIU, UART

FCIE = RIU + 0x282000
OTP_ECC = RIU + 0x203EF8
READS = {0x03: (1, 0), 0x0B: (1, 0), 0x3B: (2, 0), 0x6B: (4, 0), 0xBB: (2, 1), 0xEB: (4, 1)}
MODES = {0: 0x03, 1: 0x0B, 2: 0x3B, 3: 0xBB, 0xA: 0x6B, 0xB: 0xEB}
FLIPPED, WORN, RESERVED, LOST, REPORTED = 1, 2, 3, 4, 5


def op(b, at):
    cmd, addr, addr_len, dummy, n, value = struct.unpack_from('<B3xI2B2H', b, at)
    return dict(cmd=cmd, addr=addr, addr_len=addr_len, dummy=dummy, len=n, value=value)


class Record:
    """What a chip is, from its 512-byte SNI or its 1 KiB SNIB/SNIF record."""

    def __init__(self, raw):
        self.raw = bytes(raw)
        if raw[0x100:0x104] == b'SNIF':
            info, self.more = raw[0x108:0x12C], raw[0x148:0x148 + 0x174]
            self.good = zlib.crc32(raw[0x108:0x400]) == struct.unpack_from('<I', raw, 0x104)[0]
        else:
            info, self.more = raw[0x10:0x34], raw[0x64:0x64 + 0x174]
            self.good = raw[0x50:0x5F] == b'SSTARSEMISNIV00'
            if not self.good:
                self.more = None
        self.ident = bytes(info[1:1 + info[0]])
        (self.spare, self.page, self.pages, self.blocks, _s, self.planes, _w, self.no_dma,
         self.mhz) = struct.unpack_from('<5H4B', info, 0x10)
        m = self.more or bytes(0x174)
        self.flags = struct.unpack_from('<H', m)[0]
        self.die_size = struct.unpack_from('<I', m, 0x38)[0]
        self.dies = 2 if self.flags & 0x40 else 1
        self.blocks_op, self.quad, self.read = op(m, 0x6C), op(m, 0x9C), op(m, 0xAC)
        self.program_op = op(m, 0xBC)
        self.run, self.next, self.last, self.busy = m[0xDC], op(m, 0xE0), op(m, 0xF0), op(m, 0x100)
        self.run_flags = m[0x110]
        self.ecc_on, self.ecc_type, self.mask, self.lost, self.reserved, self.limit = m[0x114:0x11A]
        self.flips, self.threshold = op(m, 0x13C), op(m, 0x14C)

    def name(self):
        return self.raw[0x1F0:0x200].split(b'\0')[0].decode('ascii', 'replace')


class Nand:
    """Whole chip-select cycles in, like board.Nor. faults: {page: FLIPPED...REPORTED},
    REPORTED is LOST by the status alone, the data is whole."""

    def __init__(self, record, data=b'', bad=(), faults=None):
        self.r = r = record
        self.size = r.page + r.spare
        self.data, self.faults = {}, dict(faults or {})
        self.regs = {0xA0: 0x7C, 0xB0: 0x18 if r.ident[0] == 0xEF else 0x10, 0xC0: 0}
        if r.blocks_op['len']:
            self.regs[r.blocks_op['addr']] = self.regs.get(r.blocks_op['addr'], 0) | r.blocks_op['value']
        self.die_regs = [dict(self.regs), dict(self.regs)]
        self.wel, self.die, self.busy, self.ecc = False, 0, [], 0
        self.row, self.ahead, self.level = 0, 0, 0
        self.cache = bytearray(b'\xff' * self.size)
        self.log, self.faulty, self.cs = [], [], False
        self.tx, self.out = bytearray(), 0
        self.tear, self.loaded, self.buffer = None, None, bytearray(b'\xff' * self.size)
        for at in range(0, len(data), r.page):
            page = data[at:at + r.page]
            if page.strip(b'\xff'):
                self.data[at // r.page] = bytearray(page.ljust(self.size, b'\xff'))
        for block in bad:
            self.put_mark(block)

    def put_mark(self, block, v=0):
        p = self.data.setdefault(block * self.r.pages, bytearray(b'\xff' * self.size))
        p[self.r.page] = v

    def wrong(self, what):
        self.faulty.append(what)

    def select(self, low):
        if low and not self.cs:
            self.tx, self.out = bytearray(), 0
        elif not low and self.cs and self.tx:
            self.finish()
        self.cs = low

    def reg(self):
        return self.die_regs[self.die]

    def load(self, page):
        level = self.faults.get(page, 0)
        d = bytearray(self.data.get(page) or b'\xff' * self.size)
        reserved_good = not self.r.ecc_on or not self.r.ecc_type & 0x80
        if level == LOST or (level == RESERVED and not reserved_good):
            for i in range(0, self.r.page, 97):
                d[i] ^= 0xA5
        level = LOST if level == REPORTED else level
        r, code = self.r, 0
        if level and r.ecc_on:
            other = [c for c in range(1, 256) if c & ~r.mask == 0 and c not in (r.lost, r.reserved)]
            code = r.lost if level == LOST else r.reserved if level == RESERVED else \
                other[0] if other else 0
        elif level:
            code = {LOST: 0x20, RESERVED: 0x30}.get(level, 0x10)
        return d, code, level

    def open(self, page):
        self.log.append(('page', page))
        if self.die == 1 and self.r.dies < 2:
            self.wrong('die 1 of 1')
        self.row = self.ahead = page
        self.cache, self.ecc, self.level = self.load(page)
        self.busy = [1, 0, 1, 0]

    def column(self, row=None):
        c = self.tx[1] << 8 | self.tx[2]
        if self.r.planes > 1:
            want = self.r.program_op if row is not None else self.r.read
            want = want['addr'] & 0x1000 if self.r.flags & 0x100 else 0x1000
            want = want if (self.row if row is None else row) & self.r.pages else 0
            if c & 0x1000 != want:
                self.wrong('plane bit of page %x' % self.row)
        elif c & 0x1000 and self.r.page == 2048:
            self.wrong('plane bit on one plane')
        return c & (0x1FFF if self.r.page > 2048 else 0xFFF)

    def status(self):
        busy = self.busy.pop(0) if self.busy else 0
        return busy | self.wel << 1 | self.ecc | (self.failed if not busy else 0)

    failed = 0

    def shift_out(self, n, dma=False):
        c = self.tx[0]
        if c == 0x9F:
            src = self.r.ident.ljust(8, b'\0')
        elif c == 0x0F:
            a = self.tx[1]
            v = self.status() if a == 0xC0 else self.reg().get(a, 0)
            r = self.r
            if r.ecc_on and r.ecc_type & 3 and a == r.flips['addr'] != 0xC0:
                if r.ecc_type & 1:
                    v = v & ~r.flips['value'] | (r.flips['value'] if self.level == WORN else 0)
                else:
                    v = v & ~r.flips['value'] | (r.limit if self.level == WORN else r.limit - 1)
            src = bytes([v & 0xFF])
        elif c in READS or (self.r.run in (1, 3) and c == self.r.next['cmd']):
            if self.busy:
                self.wrong('read while busy')
            if READS.get(c, (4, 0))[0] == 4 and self.r.flags & 0x20 and \
                    self.r.quad['value'] & ~self.reg().get(self.r.quad['addr'], 0):
                self.wrong('quad read without QE')
            return self.stream(n) if self.streaming() else self.read(n)
        else:
            src = b'\xff'
        r = bytes(src[(self.out + i) % len(src)] for i in range(n))
        self.out += n
        return r

    def streaming(self):
        if self.r.run in (1, 3) or self.r.ident[0] == 0xEF:
            o = self.r.last if self.r.run else dict(addr=0xB0, value=8)
            on = self.reg().get(o['addr'], 0) & o['value']
            return not on if self.r.run != 3 else bool(on)
        return False

    def read(self, n):
        a = self.column() + self.out
        self.out += n
        if a + n > self.size:
            self.wrong('read past the page')
        self.log.append(('read', self.row, a, n))
        return bytes(self.cache[a:a + n]).ljust(n, b'\xff')

    def stream(self, n):
        out = bytearray()
        while len(out) < n:
            at = self.out % self.r.page
            m = min(n - len(out), self.r.page - at)
            out += self.cache[at:at + m]
            self.log.append(('read', self.row, at, m))
            self.out += m
            if self.out % self.r.page == 0:
                code, level = self.ecc, self.level
                self.row += 1
                self.cache, c2, l2 = self.load(self.row)
                if len(out) < n:
                    self.log.append(('page', self.row))
                    if l2 > level:
                        code, level = c2, l2
                self.ecc, self.level = code, level
        return bytes(out)

    def lost_power(self):
        if self.tear is not None:
            self.tear -= 1
            return self.tear < 0
        return False

    def finish(self):
        t, r = self.tx, self.r
        c = t[0]
        row = int.from_bytes(t[1:4], 'big') if len(t) > 3 else 0
        if c in (0x06, 0x13, 0x10, 0xD8, 0x02, 0x32) and self.busy:
            self.wrong('command %02x while busy' % c)
        if r.dies > 1 and c in (0x13, 0x10, 0xD8):
            if self.die != (row >= r.die_size):
                self.wrong('page %x on die %d' % (row, self.die))
        if c == 0xFF:
            self.busy, self.ecc, self.failed = [1, 0, 0], 0, 0
        elif c == 0x06:
            self.wel = True
        elif c == 0x1F:
            self.reg()[t[1]] = t[2]
            self.log.append(('set', t[1], t[2], self.die))
        elif c == 0x13:
            self.failed = 0
            self.open(row)
        elif c == 0xC2 and len(t) == 2:
            self.die = t[1] & 1
        elif c in (0x02, 0x32):
            if c == 0x32 and r.quad['value'] & ~self.reg().get(r.quad['addr'], 0):
                self.wrong('quad load without QE')
            self.buffer, self.loaded = bytearray(b'\xff' * self.size), t
            self.store(t)
        elif c in (0x84, 0x34, 0xC4):
            self.store(t)
        elif c in (0x10, 0xD8):
            self.write(c, row)
        elif r.run == 2 and c in (r.next['cmd'], r.last['cmd']):
            if self.busy:
                self.wrong('command %02x while busy' % c)
            self.row = self.ahead
            self.cache, self.ecc, self.level = self.load(self.row)
            if c == r.next['cmd']:
                self.ahead += 1
                self.log.append(('page', self.ahead))
            self.busy = [1, 0]

    def store(self, t):
        a = (t[1] << 8 | t[2]) & (0x1FFF if self.r.page > 2048 else 0xFFF)
        self.buffer[a:a + len(t) - 3] = t[3:]

    def write(self, c, row):
        locked = self.reg().get(self.r.blocks_op['addr'], 0) & self.r.blocks_op['value'] \
            if self.r.blocks_op['len'] else 0
        self.busy = [1, 1, 0]
        self.failed = 0
        if not self.wel or locked:
            self.wrong('write %s' % ('locked' if locked else 'without 06h'))
            self.failed = 8 if c == 0x10 else 4
            return
        self.wel = False
        block = row // self.r.pages
        if self.lost_power():
            return
        if c == 0xD8:
            self.log.append(('erase', block))
            if block in getattr(self, 'worn', ()):
                self.failed = 4
                return
            for p in range(block * self.r.pages, (block + 1) * self.r.pages):
                self.data.pop(p, None)
                self.faults.pop(p, None)
            return
        self.log.append(('program', row))
        if self.loaded:
            self.tx, self.loaded = self.loaded, None
            self.column(row)
        else:
            self.wrong('10h without 02h')
        d = self.data.setdefault(row, bytearray(b'\xff' * self.size))
        for i, v in enumerate(self.buffer):
            d[i] &= v


def is_store(v):
    """Of a Thumb instruction's first halfword."""
    if v >> 11 in (0x1D, 0x1E, 0x1F):
        return v & 0xFE10 == 0xE800 or v & 0xFF10 == 0xF800
    return v >> 12 in (6, 7, 8, 9) and not v & 0x800 or v >> 9 in (0x28, 0x29, 0x2A, 0x5A) or \
        v >> 11 == 0x18


def after_it(code):
    """Offsets of the instructions behind each Thumb IT block of code that ends with a store."""
    ends, inside = set(), set()
    half = struct.unpack('<%dH' % (len(code) // 2), code[:len(code) & ~1])
    for i, v in enumerate(half):
        if v >> 8 != 0xBF or not v & 15:
            continue
        at, last = i + 1, 0
        for _ in range(4 - ((v & 15 & -(v & 15)).bit_length() - 1)):
            if at >= len(half):
                break
            last = half[at]
            at += 2 if last >> 11 in (0x1D, 0x1E, 0x1F) else 1
            inside.add(at)
        inside.discard(at)
        if is_store(last):
            ends.add(at)
    return [2 * x for x in ends - inside]


class NandBoard(Board):
    """soft_cs: chip select from QSPI.0A, else one transfer is one command. soc_ecc: FCIE decodes."""

    HALTS = (b'HALT]', b'Verify CRC32 Header failed!')

    def __init__(self, image, nand, soc_ecc=False, strap=0x20, soft_cs=True, fsp=FSP, **kw):
        self.soft_cs, self.soc_ecc, self.nand = soft_cs, soc_ecc, nand
        self.fsp, self.qspi = fsp, fsp + 0x200
        super().__init__(image, None, strap=strap, **kw)
        self.poke(OTP_ECC, 0 if soc_ecc else 1)
        self.thumb(image, self.base)
        self.u.mem_map(DRAM + 0x20000000, 0x1000)
        self.u.hook_add(UC_HOOK_MEM_WRITE, self.above, begin=DRAM + 0x20000000,
                        end=DRAM + 0x20000FFF)

    def thumb(self, code, base):
        """Unicorn keeps the IT state of a store that ends its block when writes are hooked."""
        for at in after_it(code):
            self.u.hook_add(UC_HOOK_CODE, self.it_over, begin=base + at, end=base + at)

    @staticmethod
    def it_over(u, *_):
        v = u.reg_read(UC_ARM_REG_CPSR)
        if v & 0x0600FC00:
            u.reg_write(UC_ARM_REG_CPSR, v & ~0x0600FC00)

    def above(self, u, _t, a, size, v, d):
        """The vendor sizes the DRAM by writes up to 1 GiB."""
        a -= 0x20000000
        u.mem_write(a, (v & (1 << 8 * size) - 1).to_bytes(size, 'little'))
        self.dram_wr(u, _t, a, size, v, d)

    def wr(self, u, t, a, size, v, d):
        super().wr(u, t, a, size, v, d)
        if a == UART and self.uart.endswith(self.HALTS):
            self.done('halted')
        if a == self.qspi + 0x28 and self.soft_cs:
            self.nand.select(not v & 2)
        elif a == self.fsp + 0x1B4 and v & 1:
            self.transfer()
        elif a == self.fsp + 0x1BC and v & 1:
            self.poke(self.fsp + 0x1B8, 0)
        elif a == BDMA and v & 1:
            self.bdma()
        elif a == FCIE + 0x114 and v & 1:
            self.decode()
        elif a == FCIE + 0x180:
            self.after(a, 0)
        elif a == FCIE + 0xFC:
            self.after(a, v & ~0x1E | (0 if v & 1 else 0x1E))

    def transfer(self):
        """Up to three commands, their sizes four bits each."""
        fsp, nand = self.fsp, self.nand
        sizes, counts = self.peek(fsp + 0x1A8), self.peek(fsp + 0x1AC)
        tx, rx = 0, 0
        for k in range(0, 12, 4):
            n, m = sizes >> k & 0xF, counts >> k & 0xF
            if not n | m:
                break
            if not self.soft_cs:
                nand.select(True)
            for _ in range(n):
                i = 0xC0 + tx if tx < 10 else 0xE0 + tx - 10
                nand.tx.append(self.u.mem_read(fsp + 2 * i - (i & 1), 1)[0])
                tx += 1
            if self.peek(fsp + 0x1E4) & 0x1000:
                self.poke(BDMA + 4, 0)
                return
            for v in nand.shift_out(m) if m else b'':
                i = 0xCA + rx
                self.u.mem_write(fsp + 2 * i - (i & 1), bytes([v]))
                rx += 1
            if not self.soft_cs:
                nand.select(False)
        self.poke(fsp + 0x1B8, 1)

    def bdma(self):
        reg = [self.peek(BDMA + 4 * i) for i in range(0x1C)]
        src, dst, n = reg[4] | reg[5] << 16, reg[6] | reg[7] << 16, reg[8] | reg[9] << 16
        dst &= 0x0FFFFFFF
        at = IMI if reg[3] & 0x2000 else DRAM
        nand = self.nand
        if reg[2] & 0xFF == 0x35:
            mode, spi = self.peek(self.qspi + 0x1C8) & 0xF, self.peek(self.qspi + 0x1F4)
            if not spi & 0x800:
                nand.wrong('three address bytes')
            nand.tx = bytearray([MODES[mode], src >> 8 & 0xFF, src & 0xFF, 0])
            nand.out = 0
            self.u.mem_write(at + dst, nand.shift_out(n, True))
            nand.tx = bytearray()
        elif reg[2] & 0xFF == 0x40:
            src &= 0x0FFFFFFF
            nand.tx += self.u.mem_read(at + src, n)
            if not self.soft_cs:
                nand.select(False)
            self.poke(self.fsp + 0x1B8, 1)
        self.poke(BDMA + 4, 8)

    def decode(self):
        def w(n):
            return self.peek(FCIE + 4 * n) | self.peek(FCIE + 4 * n + 4) << 16

        def bus(a):
            return a + (IMI if self.peek(FCIE + 0xDC) & 4 and a < 0xD0000 else DRAM)
        n = (self.peek(FCIE + 0x11C) >> 1) + 1
        main, spare = 512 * n, (self.peek(FCIE + 0x1F4) & 0xFF) * n
        if self.peek(FCIE + 0x110) & 0xFF == 0x98:
            for size, a, b in ((main, w(0x78) << 4, w(0x64)), (spare, w(0x7A) << 4, w(0x68))):
                self.u.mem_write(bus(b & 0xFFFFFFF), bytes(self.u.mem_read(bus(a & 0xFFFFFFF), size)))
            level = self.nand.level
            self.poke(FCIE + 0x14C, 2 if level == LOST else 1 if level else 0)
        else:
            for size, a, b in ((main, w(0x66), w(0x78) << 4), (spare, w(0x6A), w(0x7A) << 4)):
                self.u.mem_write(bus(b & 0xFFFFFFF), bytes(self.u.mem_read(bus(a & 0xFFFFFFF), size)))
        self.poke(FCIE + 0x180, 1)

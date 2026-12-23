#!/usr/bin/env python3
"""Run a first-stage image against a register-level model and log its RIU accesses.

The chip-specific parts (package strap, training, polled status bits) are in
tools/profiles/<family>.py, as a subclass of Soc.
"""
import struct
from unicorn import Uc, UcError, UC_ARCH_ARM, UC_MODE_ARM
from unicorn import UC_HOOK_MEM_WRITE, UC_HOOK_MEM_READ, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_SP, UC_ARM_REG_PC, UC_CPU_ARM_MAX,
                               UC_ARM_REG_CPSR, UC_ARM_REG_LR,
                               UC_ARM_REG_R0, UC_ARM_REG_R1)

IMI, RIU, DRAM = 0xA0000000, 0x1F000000, 0x20000000
TIMER = 0x1F006050
UART = 0x1F221000
IT_BITS = 0x0600FC00


def reg(bank, n):
    return RIU + bank * 0x200 + n * 4


class Soc:
    """delay: address of a delay function, or {address: ticks per unit}; its calls are logged.

    skip_delays returns from it at once, moving the clock on by what was asked for.
    """
    CPSR = 0x1D3
    CPU = UC_CPU_ARM_MAX
    TICKS_PER_READ = 400

    def __init__(self, image, dram_mb=128, regs=None, stop=None, delay=None,
                 limit=60_000_000, skip_delays=False, base=IMI):
        self.log, self.uart, self.err = [], bytearray(), None
        self.blocks, self.block, self.stale = {}, (0, 0), False
        self.ticks, self.dram_mb = 0, dram_mb
        self.stop_at, self.limit = stop, limit
        self.delays = delay if isinstance(delay, dict) else {delay: 1} if delay else {}
        self.skip_delays, self.base, self.later = skip_delays, base, []
        u = self.u = Uc(UC_ARCH_ARM, UC_MODE_ARM, self.CPU)
        u.mem_map(IMI, 0x40000)
        u.mem_map(RIU, 0x400000)
        u.mem_map(DRAM, 0x20000000)
        u.mem_map(0x16000000, 0x100000)
        u.mem_write(base, image)
        self.setup()
        for a, v in (regs or {}).items():
            self.poke(a, v)
        for a in range(0, 0x200, 4):
            self.poke(UART + a, 0xFFFF)
        self.poke(UART + 0x38, 0)
        u.hook_add(UC_HOOK_MEM_READ, self.rd, begin=RIU, end=RIU + 0x3FFFFF)
        u.hook_add(UC_HOOK_MEM_WRITE, self.wr, begin=RIU, end=RIU + 0x3FFFFF)
        u.hook_add(UC_HOOK_MEM_WRITE, self.gic, begin=0x16000000, end=0x160FFFFF)
        u.hook_add(UC_HOOK_MEM_READ, self.gic, begin=0x16000000, end=0x160FFFFF)
        self.h_dram = u.hook_add(UC_HOOK_MEM_WRITE, self.dram_wr, begin=DRAM,
                                 end=DRAM + 0x1FFFFFFF)

    def setup(self):
        """Reset values the image depends on."""

    def on_read(self, a, size):
        """Before the read of a register is logged and done: poke what it should give."""

    def on_write(self, a, size, v):
        """After a register write was logged, before memory holds it."""

    def after(self, a, v):
        """Put v in a register once the current instruction is over."""
        self.later.append((a, v))

    def poke(self, a, v):
        self.u.mem_write(a, struct.pack('<I', v))

    def peek(self, a):
        return struct.unpack('<H', self.u.mem_read(a, 2))[0]

    def gic(self, *_):
        self.done('GIC')

    def done(self, why):
        self.err = why
        self.u.emu_stop()

    def dram_wr(self, u, _t, a, size, v, _d):
        off = (a - DRAM) % (self.dram_mb << 20)
        for m in range(off, 0x20000000, self.dram_mb << 20):
            if DRAM + m != a:
                u.mem_write(DRAM + m, (v & ((1 << 8 * size) - 1)).to_bytes(size, 'little'))

    def rd(self, u, _t, a, size, _v, _d):
        if TIMER <= a < TIMER + 8:
            self.ticks += self.TICKS_PER_READ
            self.poke(TIMER, self.ticks & 0xFFFF)
            self.poke(TIMER + 4, self.ticks >> 16 & 0xFFFF)
            return
        if a & ~0x1FF == UART or 0x1F006040 <= a < 0x1F006060:
            return
        self.on_read(a, size)
        v = int.from_bytes(u.mem_read(a, size), 'little')
        self.log.append(('R', size, a, v))

    def wr(self, u, _t, a, size, v, _d):
        v &= (1 << 8 * size) - 1
        if a == UART and not self.peek(UART + 0x18) & 0x80:
            self.uart.append(v & 0xFF)
            return
        if 0x1F006040 <= a < 0x1F006060:
            return
        self.log.append(('W', size, a, v))
        self.on_write(a, size, v)

    def call(self, addr, *args):
        for r, v in zip((UC_ARM_REG_R0, UC_ARM_REG_R1), args):
            self.u.reg_write(r, v & 0xFFFFFFFF)
        self.u.reg_write(UC_ARM_REG_LR, IMI + 0x3F001)
        self.u.emu_start(addr | 1, IMI + 0x3F000, count=1000)
        return self.u.reg_read(UC_ARM_REG_R0)

    def it_block(self, a):
        """The end of the IT block that starts at a, or 0."""
        code = struct.unpack('<9H', self.u.mem_read(a, 18))
        mask = code[0] & 0xF
        if not self.u.reg_read(UC_ARM_REG_CPSR) & 0x20 or code[0] >> 8 != 0xBF or not mask:
            return 0
        i = 1
        for _ in range(5 - (mask & -mask).bit_length()):
            i += 2 if code[i] >> 11 >= 0x1D else 1
        return a + 2 * i

    def step(self, a):
        """Unicorn 2.1 can carry the state of a finished IT block into the next function."""
        if a not in self.blocks:
            self.blocks[a] = self.it_block(a)
        if self.blocks[a]:
            self.block, self.stale = (a, self.blocks[a]), True
        elif self.stale and not self.block[0] < a < self.block[1]:
            v, self.stale = self.u.reg_read(UC_ARM_REG_CPSR), False
            if v & IT_BITS:
                self.u.reg_write(UC_ARM_REG_CPSR, v & ~IT_BITS)
        if self.later:
            for x in self.later:
                self.poke(*x)
            self.later.clear()
        if a in self.delays:
            n = self.u.reg_read(UC_ARM_REG_R0) * self.delays[a]
            self.log.append(('D', 0, 0, n))
            if self.skip_delays:
                self.ticks += n
                self.u.reg_write(UC_ARM_REG_PC, self.u.reg_read(UC_ARM_REG_LR))

    def run(self, sp=None, entry=IMI):
        def code(u, a, size, _d):
            self.step(a)
            if self.stop_at is not None and a == self.stop_at:
                self.done('stop')
        self.u.hook_add(UC_HOOK_CODE, code, begin=self.base, end=self.base + 0x3FFFF)
        self.u.reg_write(UC_ARM_REG_CPSR, self.CPSR)
        if sp:
            self.u.reg_write(UC_ARM_REG_SP, sp)
        try:
            self.u.emu_start(entry, 0xFFFFFFFE, count=self.limit)
        except UcError as e:
            self.err = '%s at pc %08x' % (e, self.u.reg_read(UC_ARM_REG_PC))
        return self

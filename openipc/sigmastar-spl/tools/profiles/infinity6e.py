"""infinity6e (SSC30KD, SSC30KQ, SSC338Q): any vendor IPL, g7ea8b71 is what OpenIPC ships."""
import os
import random

from unicorn import UC_HOOK_INSN_INVALID, UC_HOOK_MEM_WRITE
from unicorn.arm_const import (UC_ARM_REG_C1_C0_2, UC_ARM_REG_CPSR, UC_ARM_REG_FPEXC,
                               UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                               UC_CPU_ARM_CORTEX_A7)

from emu import DRAM, IMI, TIMER, UART, reg
from emu import Soc as Base

BOND = 0x1F203D20
PLL_LOCK, RTC_UP = reg(0x1032, 0x5D), reg(0x34, 0x15)
RTC_CTRL, RTC_ACK = reg(0x34, 0x03), reg(0x34, 0x08)
PM_UART = reg(0x35, 0)
BIST, BRIDGE = reg(0x1012, 0x70), reg(0x1022, 0x10)
SOURCE = reg(0x38, 0x70)
POST = reg(0x1004, 0)
USB_ENTRY = reg(0x1524, 0x2F)
LAST = reg(0x101E, 0x6C)
EFUSE = reg(0x1018, 0)
DRIVE_MSB = reg(0x1010, 0x6F)

STACK = 0xA0018000
FUSE_OFF_MASK = int(os.environ.get('FUSE_OFF_MASK', '0x7F'), 0)
WAKE = 0xA0030000
TRAMPOLINE = 0x20008000
RESULT = 0xA0010000
OTP_DATA = reg(0x1018, 0x0F)
OTP_CASES = [f << 24 | n for f in range(0x14) for n in (0, 1, 3, 15, 40, 254)]
VENDOR_ENTRY = IMI
VENDOR_DELAYS = None
VENDOR_END = ('source',)
PACKAGES = [0x10, 0x11, 0x18, 0x19, 0x20, 0x21, 0x22, 0x23, 0x37, 0x3F]
PROBE_PACKAGES = (0x11, 0x22, 0x37)
KEEP = {BOND, PLL_LOCK, RTC_UP, RTC_ACK, BIST, BRIDGE, SOURCE}
BANK = 1 << 25
IT_BITS = 0x0600FC00


def vendor_delay(image):
    """The function around the literal of the timer's limit register, 0x1F006048."""
    at = image.find((0x1F006048).to_bytes(4, 'little'))
    while at >= 0:
        for o in range(max(0, at - 60) & ~1, at, 2):
            if image[o:o + 2] in (b'\x70\xb5', b'\x38\xb5', b'\xf8\xb5', b'\x10\xb5') or \
                    image[o:o + 2] == b'\x2d\xe9':
                return IMI + (o - 2 if image[o - 2:o] == b'\x01\x46' else o)
        at = image.find((0x1F006048).to_bytes(4, 'little'), at + 1)
    return None


def randomise(a):
    return a not in KEEP and not EFUSE <= a < EFUSE + 0x200 and \
        a & ~0x1FF not in (UART, PM_UART) and not TIMER <= a < TIMER + 8


class Soc(Base):
    CPU = UC_CPU_ARM_CORTEX_A7
    TICKS_PER_READ = 100

    def __init__(self, image, bond=0x11, fuses=None, rtc=True, dead=0, bad_bist=0,
                 one_chip=False, pm_uart=0x60, delay=None, **kw):
        self.bond, self.fuses, self.rtc = bond, fuses or {}, rtc
        self.vendor, self.pm_uart = delay is None, pm_uart
        self.dead, self.bad_bist = dead, bad_bist
        self.one_chip = one_chip and bond & 0xF7 == 0x37
        super().__init__(image, delay=delay or vendor_delay(image), skip_delays=True, **kw)
        self.u.hook_del(self.h_dram)
        self.u.hook_add(UC_HOOK_MEM_WRITE, self.bank_wr, begin=DRAM, end=DRAM + 0x3FFFFFFF)
        self.u.hook_add(UC_HOOK_INSN_INVALID, self.coproc)

    def setup(self):
        self.u.mem_map(DRAM + 0x20000000, 0x20000000)
        self.u.mem_map(0xA0040000, 0xC0000)
        self.u.mem_map(0x14000000, 0x100000)
        self.poke(BOND, self.bond)
        self.poke(PLL_LOCK, 1)
        self.poke(BRIDGE, 0x1000)
        self.poke(RTC_UP, 0x20 if self.rtc else 0)
        self.poke(PM_UART + 0x28, self.pm_uart)
        for n, v in self.fuses.items():
            self.poke(EFUSE + 4 * n, v)

    def run(self, sp=None, entry=IMI):
        # the dual-OS builds that begin with MRC MPIDR hand the IPL to the second core
        if entry == IMI and self.u.mem_read(IMI + 0x20, 4) == b'\xb0\x0f\x10\xee':
            entry += 0x30
        return super().run(sp, entry)

    def in_it_block(self, a):
        for o in range(a - 2, a - 18, -2):
            it = self.peek(o)
            if it & 0xFF00 != 0xBF00 or not it & 0xF:
                continue
            o += 2
            for _ in range(5 - (it & -it & 0xF).bit_length()):
                if o == a:
                    return True
                o += 4 if self.peek(o) >> 11 >= 0x1D else 2
        return False

    def step(self, a):
        # Unicorn leaves the IT bits set after an IT block with a hooked access in it, and
        # the next translation block then starts with a conditional instruction
        cpsr = self.u.reg_read(UC_ARM_REG_CPSR)
        if cpsr & IT_BITS and not self.in_it_block(a):
            self.u.reg_write(UC_ARM_REG_CPSR, cpsr & ~IT_BITS)
        super().step(a)

    def coproc(self, u, _d):
        pc, thumb = u.reg_read(UC_ARM_REG_PC), u.reg_read(UC_ARM_REG_CPSR) >> 5 & 1
        w = int.from_bytes(u.mem_read(pc & ~1, 4), 'little')
        if thumb:
            w = w << 16 & 0xFFFF0000 | w >> 16
        if w >> 24 & 0xF not in (0xC, 0xE):
            return False
        if w >> 20 & 1 and w >> 12 & 0xF < 13:
            u.reg_write(UC_ARM_REG_R0 + (w >> 12 & 0xF), 0)
        u.reg_write(UC_ARM_REG_PC, pc + 4 | thumb)
        return True

    def bank_wr(self, u, _t, a, size, v, _d):
        if (a - DRAM) % BANK or size != 4:
            return
        if a == DRAM + 16 * BANK and self.dead:
            self.dead -= 1
            for m in range(0, 32):
                self.after(DRAM + m * BANK, 0xDEAD0000 + m)
            return
        if self.one_chip and self.peek(reg(0x1012, 1)) & 4:
            self.after(a, 0xDEAD)
            return
        off = (a - DRAM) % (self.dram_mb << 20)
        for m in range(off, 0x40000000, self.dram_mb << 20):
            if DRAM + m != a:
                u.mem_write(DRAM + m, (v & 0xFFFFFFFF).to_bytes(4, 'little'))

    def wr(self, u, t, a, size, v, d):
        super().wr(u, t, a, size, v, d)
        if a == UART and (self.uart.rstrip()[-6:] == b'[HALT]' or
                          self.uart[-7:] == b'failed!'):
            self.done('halt')

    def on_write(self, a, size, v):
        if a == BIST and v & 1:
            fail = self.bad_bist > 0
            self.bad_bist -= 1
            self.after(BIST, v | 0x8000 | (0x2000 if fail else 0))
        elif a == POST and v == 0xA002:
            self.log.clear()
        elif a == LAST and v == 3 and self.vendor:
            self.done('source')
        elif a == RTC_CTRL:
            self.after(RTC_ACK, {0: 0, 1: 8, 3: 0, 7: 8, 5: 0}[v & 7])


def probe():
    return dict(fuses={n: 0xFFFF for n in range(0x54, 0x60)})


def fuses(r):
    f = {n: r.getrandbits(16) for n in range(0x40, 0x60)}
    for n in (0x52, 0x53):
        f[n] = r.choice([0x0D, 0x6D, 0x41, 0x1D, 0, r.getrandbits(7), r.getrandbits(7)]) & \
            FUSE_OFF_MASK
    return f


def reset_values(r, rmw):
    # 1010.6f bits 3 and 7: the vendor's step of the 2d[7:4] drive code clears 7 in place of 3
    # 1524.3f: 2xxx is an address to resume at, which resume_differs() tries
    keep = {DRIVE_MSB: ~0x88, USB_ENTRY + 0x40: 0x0FFF}
    return {a: r.getrandbits(16) & keep.get(a, ~0) for a in sorted(rmw)}


def scenario(bond, seed, rmw):
    r = random.Random(bond << 16 | seed)
    if seed == 0:
        return dict(dram_mb=128)
    return dict(dram_mb=r.choice([32, 64, 128, 256, 512, 1024]), fuses=fuses(r),
                rtc=r.random() < 0.8,
                pm_uart=r.choice([0, 0x60, 0x60]), regs=reset_values(r, rmw))


def stress_scenario(seed):
    r = random.Random(seed)
    kind = seed % 4
    return dict(dram_mb=r.choice([64, 128, 256]), fuses=fuses(r), dead=kind == 0,
                bad_bist=kind == 1, one_chip=kind == 2)


def tolerated(ev, eo, uart):
    """The retry after a dead DRAM ends in the reset value the package started with, 1F."""
    restarted = False
    if len(ev) != len(eo):
        return False
    for a, b in zip(ev, eo):
        restarted |= a[2] == reg(0x1012, 0) and a[3] == 0 and 'ReInit' in uart
        if a != b and not (restarted and a == ('W', 2, reg(0x1012, 0), 0x0F) and
                           b == ('W', 2, reg(0x1012, 0), 0x1F)):
            return False
    return True


def vendor_marks(image):
    return (0x5A5A55AA).to_bytes(4, 'little') in image


def writes(s):
    return [x for x in s.log if x[0] != 'R']


def resume_differs(vendor, ours, sym, bond, seed, spoil, usb=0):
    logs = []
    mark = [0x5F474953, 0x00525453, WAKE, 0, 1, 0x5A5A55AA]
    if spoil is not None:
        mark[spoil] ^= 1 << seed % 32
    for image, delay, stop, entry in ((vendor, None, WAKE, VENDOR_ENTRY),
                                      (ours, sym['delay_ticks'], WAKE, sym['entry'])):
        if spoil is not None:
            stop = None if delay is None else sym['ddr_done']
        s = Soc(image, bond=bond, delay=delay, stop=stop, **scenario(bond, seed, set()))
        for i, v in enumerate(mark):
            s.poke(DRAM + 4 * i, v)
        s.u.mem_write(TRAMPOLINE, bytes.fromhex('04f01fe5') + WAKE.to_bytes(4, 'little'))
        s.poke(USB_ENTRY, usb & 0xFFFF)
        s.poke(USB_ENTRY + 0x40, usb >> 16)
        logs.append((writes(s.run(STACK, entry)), s.err))
    return logs[0][0] != logs[1][0] or \
        [x[1] for x in logs] != (['stop', 'stop'] if spoil is None else ['source', 'stop'])


def service(image, op, where, v, delay):
    s = Soc(image, delay=delay)
    s.after(OTP_DATA, 0x5A)
    for r, x in zip((UC_ARM_REG_R0, UC_ARM_REG_R0 + 1, UC_ARM_REG_R0 + 2), (op, where, v)):
        s.u.reg_write(r, x)
    s.u.reg_write(UC_ARM_REG_LR, WAKE)
    s.u.reg_write(UC_ARM_REG_C1_C0_2, 0xF00000)
    s.u.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
    s.stop_at = WAKE
    s.run(STACK, IMI + 0x10)
    return writes(s), bytes(s.u.mem_read(RESULT, 300)), s.err


def extra_checks(vendor, ours, sym):
    bad = 0
    if b'resume at ' in ours and not vendor_marks(vendor):
        for n in range(40):
            args = PACKAGES[n % len(PACKAGES)], n, None if n < 30 else 0
            if resume_differs(vendor, ours, sym, *args, TRAMPOLINE + (n >= 30 and 1 << 28)):
                print('USB resume, package %02x seed %d spoiled %s differs' % args)
                bad += 1
    elif b'resume at ' in ours:
        for n in range(60):
            args = PACKAGES[n % len(PACKAGES)], n, None if n < 40 else (0, 1, 4, 5)[n % 4]
            if resume_differs(vendor, ours, sym, *args):
                print('resume, package %02x seed %d mark word %s differs' % args)
                bad += 1
    if 'otp_service' in sym:
        for op in range(4):
            for where in OTP_CASES:
                for v in (0, 0x7F, 0x1234, 0x12345678):
                    a, b = service(vendor, op, where, v, None), \
                        service(ours, op, where, v, sym['delay_ticks'])
                    if a != b or a[2] != 'stop':
                        bad += 1
                        if bad < 4:
                            print('eFuse service %d %08x %x differs: %s, %s, %d %d writes' %
                                  (op, where, v, a[2], b[2], len(a[0]), len(b[0])))
    return bad

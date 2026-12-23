"""infinity6b0 (SSC333, SSC335, SSC337): compared with five vendor builds.

g24c6467 knows the most packages and is followed register by register. What the
others do differently is in RULES, applied before the traces are compared.
"""
import hashlib
import random

from unicorn.arm_const import UC_ARM_REG_CPSR, UC_ARM_REG_PC

from emu import TIMER, UART
from emu import Soc as Base


def at(bank, n, byte=0):
    return 0x1F000000 + (bank << 9) + (n << 2) + byte


BOND = at(0x101E, 0x48)
EFUSE = at(0x0020, 0)
BIST = at(0x1012, 0x70)
STRAP = at(0x000E, 0x1F)
MARK = at(0x000E, 0x12)
PLL_LOCK = at(0x1032, 0x5D)
PACKAGE = at(0x1004, 0x10)
GATE = at(0x1038, 0x17)
USB = at(0x1420, 0)
TRIMS = range(at(0x1015, 0x50), at(0x1015, 0x5A), 4)
UTMI = at(0x1421, 0x16)

STACK = 0xA0018000
VENDOR_ENTRY = 0xA0000040
VENDOR_DELAYS = {}
WINDOW = 'Invalid memory read (UC_ERR_READ_UNMAPPED)'
VENDOR_END = ('NOR',)

# md5: name, address of the delay function
BUILDS = {
    '68473b69f4f5ef6ba64c7ecb6e2d6f2b': ('g24c6467', 0xA0000DE0),
    '729297199d62adfe1dc568a31f7eb3ab': ('g40bd5ed', 0xA0000DC8),
    'a8f6edb29d4212554d02b00b5785d1ec': ('g05c44be', 0xA0000EC4),
    'bb9d7c399fc8749a1bb618bf0d6b2403': ('g8e218b4', 0xA0000E4C),
    'f8ad00f0d9bf704373a8fe8e89455bfa': ('g5f1da5a', 0xA0000E10),
}
REFERENCE = 'g24c6467'
# vendor builds compared with our build made with other options, in DIR-<name>
VARIANT = {}
PACKAGES = [0x01, 0x02, 0x05, 0x0A, 0x0B, 0x0D, 0x11, 0x15, 0x19]
# g5f1da5a has an earlier tuning of package 15: weaker pads, other write delays
MISSING = {'g40bd5ed': (0x0D,), 'g05c44be': (0x0D,), 'g8e218b4': (0x0D,),
           'g5f1da5a': (0x0D, 0x15)}
PROBE_PACKAGES = (0x05, 0x0B)
KEEP = {BOND, STRAP, MARK, PLL_LOCK, BIST}


def randomise(a):
    return a not in KEEP and not EFUSE <= a < EFUSE + 0xC0 and \
        a & ~0x1FF != UART and not TIMER <= a < TIMER + 8


class Soc(Base):
    # the last vendor build run: ours is compared with it by the same rules
    against = None

    def __init__(self, image, bond=0, efuse=None, **kw):
        self.bond, self.efuse = bond, efuse
        self.vendor = self.builds().get(hashlib.md5(image).hexdigest())
        if self.vendor:
            Soc.against = self.vendor[0]
            kw['delay'] = self.vendor[1]
        super().__init__(image, skip_delays=True, **kw)

    def setup(self):
        self.poke(BOND, self.bond)
        self.poke(STRAP, 0x7800)
        self.poke(PLL_LOCK, 1)
        for i, v in enumerate(self.efuse or []):
            self.poke(EFUSE + 4 * i, v)

    def on_write(self, a, size, v):
        if a == BIST and v & 1:
            self.after(BIST, v | 0x8000)

    def builds(self):
        return BUILDS

    def rules(self):
        return RULES

    def pc(self):
        return '%08x' % self.u.reg_read(UC_ARM_REG_PC)

    def step(self, a):
        """Unicorn 2.1 keeps the state of an IT block that ended in a hooked store."""
        psr = self.u.reg_read(UC_ARM_REG_CPSR)
        if psr & 0x0600FC00:
            self.u.reg_write(UC_ARM_REG_CPSR, psr & ~0x0600FC00)
            self.u.reg_write(UC_ARM_REG_PC, a | 1)
            return
        if self.u.mem_read(a, 2) == b'\xfe\xe7':
            self.done('hang')
            return
        super().step(a)

    def run(self, *a):
        super().run(*a)
        if self.err and self.err.startswith(WINDOW):
            self.err = 'NOR'
        log = [x for x in self.log if x[0] != 'R']
        for rule in self.rules().get(Soc.against, ()):
            log = rule(log)
        self.log = log + [x for x in self.log if x[0] == 'R']
        return self


def masked(regs, keep):
    """A field the older builds set differently or not at all: compared without it."""
    return lambda log: [x[:3] + (x[3] & keep,) if x[0] == 'W' and x[2] in regs else x
                        for x in log]


def without(*regs):
    return lambda log: [x for x in log if x[0] != 'W' or x[2] not in regs]


def no_gate(log):
    """Only g24c6467 and g40bd5ed close the bus clock gate before they switch it."""
    out = []
    for i, x in enumerate(log):
        n = log[i + 1:i + 3]
        if x[0] == 'W' and x[2] == GATE and not x[3] & 0x10 and len(n) == 2 and \
                n[0][2] == n[1][2] == GATE and n[0][3] in (8, 0xC):
            continue
        out.append(x)
    return out


def no_uart_pads(log):
    """g8e218b4 was built for a board with the console elsewhere and one more pad setting."""
    first = max(i for i, x in enumerate(log) if x[2] == at(0x1038, 0x34)) + 1
    last = next(i for i, x in enumerate(log) if x[2] == at(0x1033, 0x48))
    return log[:first] + log[last:]


two_strap_bits = masked({PACKAGE}, ~0xC000)
no_phy_flag = masked({PACKAGE}, ~0x0200)
any_voltage = (masked({at(0x0014, 0x12)}, ~8), masked({at(0x000F, 0x08)}, ~2))
old_arbiter = (without(at(0x1012, 0x2A), at(0x1012, 0x4A)),
               masked({at(0x1012, 0x20), at(0x1012, 0x40)}, ~0x0100))
no_wide_utmi = without(at(0x1421, 0x16), at(0x1421, 0x17))

RULES = {
    'g24c6467': (two_strap_bits,),
    'g40bd5ed': (two_strap_bits, no_phy_flag),
    'g05c44be': (no_gate,),
    'g8e218b4': (no_gate, two_strap_bits, no_phy_flag, no_uart_pads) + any_voltage,
    'g5f1da5a': (no_gate, no_wide_utmi) + old_arbiter,
}


def probe():
    fuses = [0xFFFF] * 0x30
    fuses[5] = 0xFFE4
    return dict(efuse=fuses, regs={USB: 0x18})


def scenario(bond, seed, rmw):
    r = random.Random(bond << 16 | seed)
    if seed == 0:
        return dict(dram_mb=64)
    fuses = [r.getrandbits(16) for _ in range(0x30)]
    if fuses[5] >> 3 & 3 in (1, 2):
        fuses[5] ^= 8 if fuses[5] & 8 else 16
    regs = {a: r.getrandbits(16) for a in sorted(rmw)}
    # codes that do not wrap from 31 to 0, and a clear bit where the vendor clears another
    for a in TRIMS:
        regs[a] = regs.get(a, 0) & 0x1C1C
    regs[UTMI] = regs.get(UTMI, 0) & 0x7FFF
    return dict(dram_mb=r.choice([32, 64, 128, 256, 512]), efuse=fuses, regs=regs)

"""infinity6 (SSC323, SSC325, SSC327DE): compared with six vendor builds.

The SDK's (46f4be6, OpenIPC ships it) is followed register by register, and g2cd6de2 is the
same code. f94373c and 1cfaee6 do the same things in infinity6b0's order.
"""
from profiles import infinity6b0 as base
from profiles.infinity6b0 import (BIST, EFUSE, MARK, PACKAGE, STACK, TRIMS, USB,  # noqa: F401
                                  VENDOR_DELAYS, VENDOR_ENTRY, at, randomise, without)

VENDOR_END = ('NOR', 'published')
BUILDS = {
    'dd5ffd05e3ae913cb7bf301205af9774': ('g46f4be6', 0xA00004F4),
    '54bb7ad65dcb3a92af511ceb9451136c': ('g46f4be6-2133', 0xA00004F4),
    '58f1611dace417df8091ca4b18c49332': ('g2cd6de2', 0xA0000D80),
    '3d26db28256c1c83a008cd56970c06c3': ('gf94373c', 0xA00007DC),
    '7b5414d95bc6067cc3587f61ea92aa48': ('g1cfaee6', 0xA00008EC),
    'a963de265251c1574fdb97e5819160eb': ('gf1d3932', 0xA0000858),
}
REFERENCE = 'g46f4be6'
VARIANT = {'g46f4be6-2133': 'set2', 'g1cfaee6': 'set1'}
PACKAGES = [0x01, 0x02, 0x05, 0x0A, 0x0B]
PROBE_PACKAGES = (0x05, 0x0B)
MISSING = {}


def allowed(kw):
    """g1cfaee6 stops for good at 1 or 2 in this field."""
    if kw.get('efuse') and kw['efuse'][7] >> 6 & 3 in (1, 2):
        kw['efuse'][7] ^= 0x40 if kw['efuse'][7] & 0x40 else 0x80
    return kw


def probe():
    return base.probe()


def scenario(bond, seed, rmw):
    return allowed(base.scenario(bond, seed, rmw))


class Soc(base.Soc):
    def builds(self):
        return BUILDS

    def rules(self):
        return RULES

    def on_write(self, a, size, v):
        super().on_write(a, size, v)
        # this one goes on to look for an SD card
        if a == PACKAGE and self.vendor and self.vendor[0] == 'gf1d3932':
            self.done('published')


def first(log, reg):
    return next(i for i, x in enumerate(log) if x[0] == 'W' and x[2] == reg)


def ddr_then_values(log):
    """The DRAM part in order, then what every register byte was left at."""
    a = first(log, at(0x1012, 0x0F))
    b = first(log, at(0x1012, 0x78)) + 1
    left = {}
    for x in log:
        if x[0] == 'W':
            for i in range(x[1]):
                left[x[2] + i] = x[3] >> 8 * i & 0xFF
    return log[a:b] + [('W', 1, k, v) for k, v in sorted(left.items())]


def no_uart_pads(log):
    """gf1d3932 was built for a board with the console on other pads."""
    a = first(log, at(0x1038, 0x34)) + 1
    return log[:a] + log[first(log, at(0x1033, 0x48)):]


def any_delay(log):
    """gf1d3932 waits up to 30 times longer in places."""
    return [('D', 0, 0, 0) if x[0] == 'D' else x for x in log]


limits = [at(0x1012, n) for n in (0x21, 0x31, 0x41)]
later_only = [at(0x1012, n, i) for n in (0x2C, 0x3E, 0x4E, 0x5E) for i in range(2)]
RULES = {
    'g46f4be6': (),
    'g46f4be6-2133': (),
    'g2cd6de2': (),
    'gf1d3932': (no_uart_pads, any_delay),
    'gf94373c': (ddr_then_values, without(*[a + i for a in limits for i in range(2)], *later_only)),
    'g1cfaee6': (ddr_then_values, without(limits[0] + 1, *later_only)),
}

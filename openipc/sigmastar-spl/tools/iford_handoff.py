#!/usr/bin/env python3
"""ifado_handoff.py for iford: the same arguments, another flash layout.

The NOR image may be shorter than the flash. ssc029b needs a package: --machine ssc029b,bond=0x10
"""
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ifado_handoff as h  # noqa: E402

h.IPL, h.CUST, h.UBOOT = 0xE000, 0x18000, 0x1F000
# the last flash transfer
h.EXPECTED = {'1002.%02x' % n for n in range(0x01, 0x0A)}
h.EXPECTED |= {'100d.%02x' % n for n in (0, 1, 2, 3, 0x60, 0x61, 0x78, 0x79)}
# GICR_WAKER is written back with its read-only bit, the vendor writes it a second time
h.EXPECTED.add('16040014')
# DDR4 MR6: the vendor leaves the training mode on, it clears bit 3 instead of bit 7
h.EXPECTED.add('1613.11')

if __name__ == '__main__':
    with tempfile.NamedTemporaryFile() as nor:
        if len(sys.argv) > 1 and os.path.isfile(sys.argv[1]):
            nor.write(open(sys.argv[1], 'rb').read().ljust(h.FLASH, b'\xff'))
            nor.flush()
            sys.argv[1] = nor.name
        h.main()

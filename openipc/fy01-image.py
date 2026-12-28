#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0+
"""
FY01's boot partition: the mask ROM's header, the first stage and U-Boot.

The ROM reads from flash 0 "PERF", the address and the length of the first
stage, which starts at 0x100 of both the flash and the SRAM image; the rest
of the header is a signature's, unused. The first stage loads U-Boot from
0x8000 on NOR, 0x20000 (the second erase block) on NAND, and has its length
from here.

  fy01-image.py nor|nand <fy01boot.bin> <u-boot.bin> <limit> <out>
"""

import struct
import sys

SRAM = 0x38B00000
HEADER = 0x100
STAGE_MAX = 0x8000
MARK = b'UBOOTLEN'
UBOOT = {'nor': 0x8000, 'nand': 0x20000}


def main():
    medium, stage, uboot, limit, out = sys.argv[1:]
    stage = open(stage, 'rb').read()
    uboot = open(uboot, 'rb').read()
    limit = int(limit, 0)
    at = UBOOT[medium]

    if stage.count(MARK) != 1:
        sys.exit("no place for U-Boot's length in the first stage")
    size = stage.index(MARK) + len(MARK)
    # Whole words: the first stage copies nothing less
    uboot += b'\0' * (-len(uboot) % 4)
    stage = stage[:size] + struct.pack('<I', len(uboot)) + stage[size + 4:]
    stage += b'\0' * (-len(stage) % 16)
    if HEADER + len(stage) > STAGE_MAX:
        sys.exit('the first stage is too big: %d bytes' % len(stage))
    img = struct.pack('<4sII', b'PERF', SRAM + HEADER, len(stage))
    img = img.ljust(HEADER, b'\0') + stage
    img = img.ljust(at, b'\xff') + uboot
    img += b'\xff' * (-len(img) % 0x800)
    if len(img) > limit:
        sys.exit('%s: %d bytes over the boot partition' %
                 (out, len(img) - limit))
    open(out, 'wb').write(img)
    print('%s: %d bytes, %d left in the boot partition' %
          (out, len(img), limit - len(img)))


main()

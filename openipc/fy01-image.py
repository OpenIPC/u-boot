#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0+
"""
FY01's boot partition: the mask ROM's header, the first stage and U-Boot.

The ROM reads from flash 0 "PERF", the address and the length of the first
stage, which starts at 0x100 of both the flash and the SRAM image. From 0x20
is how a NAND's pages are laid out, and at 0x30 the BCH code, 24 bits of 14,
of the first 512 bytes with 0x20 to 0x6b zero. The SDK's tools/
mc-image-builder.c writes them on NOR too. The first stage loads U-Boot from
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
# Page, spare, ECC bits and place; codewords, spare each, pages per block
NAND = (0x800, 0x40, 8, 18), (2, 32, 64)
BCH24 = int('1e584c01b0058e8ecddf3be6deb438138197b7c6376fbb4f057b5288'
            '91123c0c42fcf9bf1a08882582f05', 16)
UBOOT = {'nor': 0x8000, 'nand': 0x20000}


def bch24(data):
    n = int.from_bytes(data, 'big') << 336
    while n >> 336:
        n ^= BCH24 << (n.bit_length() - 337)
    return n.to_bytes(42, 'big')


def nand_header(img):
    img = bytearray(img.ljust(0x200, b'\0'))
    img[0x20:0x6c] = bytes(0x4c)
    ecc = bch24(img[:0x200])
    struct.pack_into('<4I42s6x3I', img, 0x20, *NAND[0], ecc, *NAND[1])
    return bytes(img)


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
    img = nand_header(img.ljust(HEADER, b'\0') + stage)
    img = img.ljust(at, b'\xff') + uboot
    img += b'\xff' * (-len(img) % 0x800)
    if len(img) > limit:
        sys.exit('%s: %d bytes over the boot partition' %
                 (out, len(img) - limit))
    open(out, 'wb').write(img)
    print('%s: %d bytes, %d left in the boot partition' %
          (out, len(img), limit - len(img)))


main()

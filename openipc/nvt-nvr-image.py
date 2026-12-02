#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0+
#
# Build the U-Boot image of a Novatek NVR die, NA51103 (NT98331, NT98332)
# or NA51090 (NT98633).
#
#   nt98331, nt98332
#            SPI NOR, Xiongmai's AArch32 loaders (FW98331A, FW98332A,
#            board/novatek/na511xx/loader): the boot area from 0, ready
#            for a programmer. The loader (64 KiB, its device tree
#            inside) at 0, U-Boot from 0x10000 (partition_boot) as a
#            bare LZMA stream ("compress header 0x5D"), the image ending
#            at 0x2F000: Xiongmai keeps the board's 1 KiB HWID block at
#            0x2FC00, inside partition_boot, and the image must not cover
#            it, nor its 4 KiB sector. OpenIPC's environment is at
#            0x40000. The loader unpacks U-Boot to
#            /nvt_memory_cfg/uboot and jumps to the HEADINFO's CodeEntry
#            in AArch32.
#   nt98332-a64
#            SPI NOR, the AArch64 FW98332A loader (NBD80N36RA-KL): the
#            device tree's partition_boot (0x20000) holds U-Boot as a bare
#            LZMA stream; the environment follows at 0x40000, so the slot
#            is 128 KiB. The loader, its tree and BL31 stay as the board
#            has them: the image is the slot alone.
#   nt98633  SPI NAND, the SDK's loader: partition_uboot (0xC0000,
#            0xE0000 long) holds a BCL1 LZMA container; the slot alone.
#
# Behind a BL31 (nt98332-a64, nt98633) the loader unpacks U-Boot to
# /nvt_memory_cfg/uboot and BL31 enters it at the HEADINFO's CodeEntry,
# in AArch64 at EL2.
#
# usage: nvt-nvr-image.py [--loader LOADER] SOC U-BOOT.BIN TEXT_BASE OUTPUT [FLASH]
#
# LOADER is required for the AArch32 parts. With FLASH (a dump of the
# board's flash, NOR as read, or NAND data without OOB) the image is also
# written into a copy of it, OUTPUT.flash.

import lzma
import struct
import sys

HEADINFO = 0x300
HI_CODE_ENTRY = HEADINFO + 0x00
HI_BIN_LENGTH = HEADINFO + 0x68
HI_CHECKSUM = HEADINFO + 0x6C

BCL1_LZMA = 11

SOCS = {
    # slot offset, slot size, container, image offset (0: from the loader)
    # to 0x2F000: the 4 KiB sector of the HWID block (0x2FC00) stays off
    'nt98331': (0x10000, 0x1F000, 'lzma', 0),
    'nt98332': (0x10000, 0x1F000, 'lzma', 0),
    'nt98332-a64': (0x20000, 0x20000, 'lzma', None),
    'nt98633': (0xC0000, 0xE0000, 'bcl1', None),
}
LOADER_SIZE = 0x10000


def nvt_sum(data):
    """The Novatek checksum: sum of each 16-bit word plus its index"""
    words = struct.unpack('<%dH' % (len(data) // 2), data[:len(data) & ~1])
    return (sum(words) + sum(range(len(words)))) & 0xffff


def headinfo(uboot, text_base):
    """Fill in the length and the checksum, as for the NA51089 loader"""
    img = bytearray(uboot)
    if len(img) & 1:
        img += b'\0'
    entry = struct.unpack_from('<I', img, HI_CODE_ENTRY)[0]
    if entry != text_base:
        sys.exit('HEADINFO CodeEntry %#x is not the link address %#x'
                 % (entry, text_base))
    struct.pack_into('<II', img, HI_BIN_LENGTH, len(img), 0)
    struct.pack_into('<I', img, HI_CHECKSUM, -nvt_sum(img) & 0xffff)
    assert nvt_sum(img) == 0
    return bytes(img)


def lzma_alone(data, dict_size):
    filters = [{'id': lzma.FILTER_LZMA1, 'preset': 9 | lzma.PRESET_EXTREME,
                'dict_size': dict_size, 'lc': 3, 'lp': 0, 'pb': 2}]
    return bytearray(lzma.compress(data, format=lzma.FORMAT_ALONE,
                                   filters=filters))


def bare_lzma(data):
    """
    What Xiongmai's vendor U-Boot slot holds: an .lzma stream with a
    16 MiB dictionary and an unknown size (an end marker), as LZMA Utils
    write it.
    """
    return bytes(lzma_alone(data, 1 << 24))


def bcl1_lzma(data):
    """
    BCL1 container, as the SDK's bfc writes it: the FourCC, the checksum
    (u16 LE, over the whole container), the algorithm (u16 BE), the
    unpacked and packed sizes (u32 BE), then an .lzma stream whose 64-bit
    size field holds the 32-bit length twice (the board's own U-Boot is
    packed that way).
    """
    packed = lzma_alone(data, 1 << 18)
    struct.pack_into('<II', packed, 5, len(data), len(data))
    bcl = bytearray(b'BCL1' + struct.pack('>HHII', 0, BCL1_LZMA,
                                         len(data), len(packed)))
    bcl += packed
    struct.pack_into('<H', bcl, 4, -nvt_sum(bcl) & 0xffff)
    return bytes(bcl)


def main():
    args = sys.argv[1:]
    loader = None
    if args[:1] == ['--loader'] and len(args) > 1:
        loader = open(args[1], 'rb').read()
        args = args[2:]
    if len(args) not in (4, 5) or args[0] not in SOCS:
        sys.exit('usage: nvt-nvr-image.py [--loader LOADER] {%s} U-BOOT.BIN '
                 'TEXT_BASE OUTPUT [FLASH]' % ','.join(SOCS))
    soc = args[0]
    offset, size, kind, start = SOCS[soc]
    uboot = open(args[1], 'rb').read()
    text_base = int(args[2], 0)

    img = headinfo(uboot, text_base)
    blob = bare_lzma(img) if kind == 'lzma' else bcl1_lzma(img)
    if len(blob) > size:
        sys.exit('U-Boot is %d bytes packed, %d too many for its %d KiB slot '
                 '(to %#x)' % (len(blob), len(blob) - size, size >> 10,
                               offset + size))
    slot = blob + b'\xff' * (size - len(blob))
    if start is None:
        out = slot
        start = offset
    else:
        if loader is None:
            sys.exit('%s: the image starts with the loader: --loader' % soc)
        if len(loader) != LOADER_SIZE or loader[:4] != bytes.fromhex(
                '280000fe'):
            sys.exit('%s: not a %d KiB NA51103 loader' %
                     (sys.argv[2], LOADER_SIZE >> 10))
        out = loader + slot
        assert len(out) == offset + size
    open(args[3], 'wb').write(out)
    print('%s: U-Boot %d packed (%d), for flash %#x..%#x' %
          (args[3], len(blob), len(uboot), start, start + len(out)))

    if len(args) == 5:
        flash = bytearray(open(args[4], 'rb').read())
        if len(flash) < start + len(out):
            sys.exit('%s is too small' % args[4])
        flash[start:start + len(out)] = out
        open(args[3] + '.flash', 'wb').write(flash)
        print('%s.flash: %s with this U-Boot' % (args[3], args[4]))


if __name__ == '__main__':
    main()

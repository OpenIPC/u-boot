#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0+
#
# Build the U-Boot image of a Novatek NVR die, NA51103 (NT98331, NT98332)
# or NA51090 (NT98633).
#
#   nt98331  SPI NOR, Xiongmai's AArch32 loader (FW98331A,
#            board/novatek/na511xx/loader): the boot area from 0, ready
#            for a programmer. The loader (64 KiB, its device tree
#            inside) at 0, U-Boot from 0x10000 (partition_boot) as a
#            bare LZMA stream ("compress header 0x5D"), the image ending
#            at OpenIPC's environment, 0x40000. The loader unpacks U-Boot to
#            /nvt_memory_cfg/uboot and jumps to the HEADINFO's CodeEntry
#            in AArch32.
#   nt98332  SPI NOR, the NBD80N36RA-KL-V3's AArch64 FW98332A
#            (board/novatek/na511xx/loader): the boot area from 0, ready
#            for a programmer. The loader, its device tree (0x10000) and
#            BL31 in 128 KiB, U-Boot from 0x20000 (partition_boot) as a
#            bare LZMA stream, the image ending at OpenIPC's environment,
#            0x40000.
#   nt98633  SPI NAND, the SDK's loader: partition_uboot (0xC0000,
#            0xE0000 long) holds a BCL1 LZMA container; the slot alone.
#
# Behind a BL31 (nt98332, nt98633) the loader unpacks U-Boot to
# /nvt_memory_cfg/uboot and BL31 enters it at the HEADINFO's CodeEntry,
# in AArch64 at EL2.
#
# usage: nvt-nvr-image.py [--loader LOADER] SOC U-BOOT.BIN TEXT_BASE OUTPUT
#
# LOADER is required for the NA51103 parts.

import hashlib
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
    # to the environment at 0x40000
    'nt98331': (0x10000, 0x30000, 'lzma', 0),
    'nt98332': (0x20000, 0x20000, 'lzma', 0),
    'nt98633': (0xC0000, 0xE0000, 'bcl1', None),
}
# board/novatek/na511xx/loader/README
LOADER_SHA256 = {
    'nt98331': 'a0c43b3a60cb139bc0420a9fa787eefe3ee88a24c7bb93eb81bdac0785bf2749',
    'nt98332': '98d1e8b1ce07fb2add2316005327a3b74b4698e1e7d3d7c48581645c09f14671',
}
# /nvt_memory_cfg/uboot of the boards' loader trees
ENTRY = {'nt98331': 0x0E000000, 'nt98332': 0x1E000000, 'nt98633': 0x3E000000}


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
    if len(args) != 4 or args[0] not in SOCS:
        sys.exit('usage: nvt-nvr-image.py [--loader LOADER] {%s} U-BOOT.BIN '
                 'TEXT_BASE OUTPUT' % ','.join(SOCS))
    soc = args[0]
    offset, size, kind, start = SOCS[soc]
    uboot = open(args[1], 'rb').read()
    text_base = int(args[2], 0)
    if text_base != ENTRY[soc]:
        sys.exit('%s: the loader starts U-Boot at %#x, not %#x'
                 % (soc, ENTRY[soc], text_base))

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
        if len(loader) != offset or loader[:4] != bytes.fromhex(
                '280000fe'):
            sys.exit('%s: not a %d KiB NA51103 loader' %
                     (sys.argv[2], offset >> 10))
        if hashlib.sha256(loader).hexdigest() != LOADER_SHA256[soc]:
            sys.exit('%s: not the %s loader of the loader README (sha256)'
                     % (sys.argv[2], soc))
        out = loader + slot
        assert len(out) == offset + size
    open(args[3], 'wb').write(out)
    print('%s: U-Boot %d packed (%d), for flash %#x..%#x' %
          (args[3], len(blob), len(uboot), start, start + len(out)))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Boot images with openipl in place of the vendor's IPL and IPL_CUST.

mkboot.py --soc FAMILY --ipl ipl.bin --uboot u-boot.bin [--tfa u-bl32.bin] --out boot.bin
    A NOR boot image from sources alone: openipl, then U-Boot, xz-compressed in a uImage.
    ifliegen also needs TF-A, and gets a partition table that names it.

mkboot.py --soc FAMILY --ipl ipl.bin --into stock.bin --out boot.bin
    Puts openipl in an image that has the vendor's stages, on NOR or, for an IPL built with
    NAND=1, SPI NAND (without spare bytes): every IPL is replaced, every IPL_CUST erased.
    The flash tables stay.
"""
import argparse
import lzma
import struct
import sys
import time
import zlib

BOOT = 0x40000
RUN = 0x23E00000
# where the ROM takes the IPL from, what follows it, where U-Boot is
NOR = {
    'infinity3': (0x4000, 0x10000, 0x20000),
    'infinity2m': (0, 0xF000, 0x20000),
    'infinity6': (0, 0xF000, 0x20000),
    'infinity6b0': (0, 0xF000, 0x20000),
    'infinity6e': (0, 0xF000, 0x20000),
    'infinity6c': (0, 0x9000, 0x20000),
    'mercury6': (0, 0x8000, 0x20000),
    'ifado': (0, 0x8000, 0x20000),
    'iford': (0, 0xE000, 0x1F000),
    'ifliegen': (0, 0xC000, 0x24000),
}
IFLIEGEN_CIS, IFLIEGEN_PARTS, IFLIEGEN_TFA = 0xC000, 0xD000, 0x1D000
NAND_BLOCK = 0x20000


def read(path):
    with open(path, 'rb') as f:
        return f.read()


def uimage(uboot, name):
    data = lzma.compress(uboot, format=lzma.FORMAT_XZ, check=lzma.CHECK_CRC64, preset=6)
    head = struct.pack('>7I4B32s', 0x27051956, 0, int(time.time()), len(data), RUN, RUN,
                       zlib.crc32(data), 17, 2, 2, 3, name.encode()[:32])
    return head[:4] + struct.pack('>I', zlib.crc32(head)) + head[8:] + data


def parts_table(parts):
    recs = b''.join(n.encode().ljust(16, b'\0') + bytes((0, 0, 1, group)) +
                    struct.pack('<III', at, size, 0) for n, at, size, group in parts)
    body = struct.pack('<I', len(recs)) + recs
    return b'SSTARSEMICIS0001' + struct.pack('<I', sum(body)) + body


def put(img, what, at, room, data):
    if len(data) > room:
        sys.exit('%s: %u bytes, it has %u' % (what, len(data), room))
    img[at:at + len(data)] = data


def fresh(a, ipl):
    if a.soc not in NOR:
        sys.exit('%s does not boot from NOR' % a.soc)
    at, end, uboot_at = NOR[a.soc]
    img = bytearray(b'\xff' * BOOT)
    put(img, 'IPL', at, end - at, ipl)
    uboot = uimage(read(a.uboot), 'OpenIPC U-Boot ' + a.soc)
    put(img, 'UBOOT', uboot_at, BOOT - uboot_at, uboot)
    if a.soc == 'ifliegen':
        parts = [('IPL', 0, end, 1), ('CIS', IFLIEGEN_CIS, 0xA000, 1),
                 ('UBOOT', uboot_at, BOOT - uboot_at, 1), ('ENV', BOOT, 0x10000, 0)]
        if a.tfa:
            room = uboot_at - IFLIEGEN_TFA
            put(img, 'TF-A', IFLIEGEN_TFA, room, read(a.tfa))
            parts.insert(2, ('TF_A', IFLIEGEN_TFA, room, 1))
        put(img, 'partition table', IFLIEGEN_PARTS, 0x1000, parts_table(parts))
    print('%s: IPL %u of %u bytes, UBOOT %u of %u' %
          (a.out, len(ipl), end - at, len(uboot), BOOT - uboot_at))
    return img


def stages(img, magics):
    for at in range(0, len(img) - 16, 0x800):
        if img[at + 4:at + 8] in magics:
            yield at, struct.unpack_from('<I', img, at + 8)[0] & 0xFFFFFF


def into(a, ipl):
    img = bytearray(read(a.into))
    ours, cust = list(stages(img, (b'IPL_',))), list(stages(img, (b'IPLC', b'IPLN')))
    nand = b'SNI' in img[:4] or b'MSTARSEMIUSFDCIS' in img[:0x20]
    if not ours:
        sys.exit('%s has no IPL' % a.into)
    for at, size in cust:
        img[at:at + size] = b'\xff' * size
    if a.soc == 'ifliegen' and not a.keep_tfa:
        at, room = (3 * NAND_BLOCK, NAND_BLOCK) if nand else (IFLIEGEN_TFA, NOR[a.soc][2] - IFLIEGEN_TFA)
        img[at:at + room] = b'\xff' * room
    for at, size in ours:
        room = NAND_BLOCK if nand else NOR[a.soc][1] - NOR[a.soc][0]
        if not nand and at != NOR[a.soc][0]:
            continue
        others = [x for x, _ in ours + cust if x > at]
        room = min([room] + [x - at for x in others])
        img[at:at + size] = b'\xff' * size
        put(img, 'IPL at 0x%x' % at, at, room, ipl)
        print('%s: IPL at 0x%x, %u of %u bytes' % (a.out, at, len(ipl), room))
    return img


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--soc', required=True, help='chip family')
    p.add_argument('--ipl', required=True)
    p.add_argument('--uboot')
    p.add_argument('--tfa', help="ifliegen: the vendor's TF-A, for openipl with TFA=1")
    p.add_argument('--into')
    p.add_argument('--keep-tfa', action='store_true', help="ifliegen: leave the vendor's TF-A in it")
    p.add_argument('--out', required=True)
    p.add_argument('--pad', type=lambda x: int(x, 0), default=0, help='fill up to this size')
    a = p.parse_args()
    if bool(a.uboot) == bool(a.into):
        p.error('one of --uboot and --into')
    img = bytes((into if a.into else fresh)(a, read(a.ipl))).rstrip(b'\xff')
    with open(a.out, 'wb') as f:
        f.write(img.ljust(a.pad, b'\xff'))


if __name__ == '__main__':
    main()

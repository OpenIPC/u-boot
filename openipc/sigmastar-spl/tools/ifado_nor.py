#!/usr/bin/env python3
"""ifado_nor.py OUR-NOR.bin IPL.bin IPL_CUST.bin OUT.bin

An Ifado boot image with the vendor's two stages, from ours and their files: the vendor's IPL
looks for the flash tables behind itself, at the next 4 KiB, with IPL_CUST 0xA000 further.
"""
import struct
import sys

MAGIC = b'SSTARSEMICIS0001'
OURS, TABLES, UBOOT = 0x8000, 0xA000, 0x20000


def partitions(parts):
    recs = b''.join(name.ljust(16, b'\0') + bytes((0, 0, 1, group)) + struct.pack('<III', at, size, 0)
                    for name, at, size, group in parts)
    body = struct.pack('<I', len(recs)) + recs
    return (MAGIC + struct.pack('<I', sum(body)) + body).ljust(0x7D8, b'\0').ljust(0x1000, b'\xff')


def vendor_nor(ours, ipl, cust):
    if ours[OURS + 0x1000:OURS + 0x1010] != MAGIC:
        sys.exit('not an Ifado image: no partition table at 0x%x' % (OURS + 0x1000))
    at = struct.unpack_from('<H', ipl, 8)[0] + 0xFFF & ~0xFFF
    room = UBOOT - at - TABLES
    if len(ipl) > at or len(cust) > room:
        sys.exit('the vendor stages do not fit')
    pni = partitions(((b'IPL', 0, at, 1), (b'CIS', at, TABLES, 1), (b'IPL_CUST', at + TABLES, room, 1),
                      (b'UBOOT', UBOOT, 0x20000, 1), (b'ENV', 0x40000, 0x10000, 0)))
    tables = ours[OURS:OURS + 0x1000] + pni + ours[OURS + 0x2000:OURS + TABLES]
    return ipl.ljust(at, b'\xff') + tables + cust.ljust(room, b'\xff') + ours[UBOOT:]


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    ours, ipl, cust = (open(x, 'rb').read() for x in sys.argv[1:4])
    with open(sys.argv[4], 'wb') as f:
        f.write(vendor_nor(ours, ipl, cust))


if __name__ == '__main__':
    main()

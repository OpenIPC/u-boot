#!/usr/bin/env python3
"""header_check.py VENDOR-DIR FAMILY=IPL.bin...

What the boot ROM reads of an IPL has to be as in the vendor's loaders of the family: the
size, the checksum, the mark after it and whether the last word is "_LPI".
"""
import glob
import struct
import sys

from mkipl import crc16


def rules(d):
    size, crc, mark = struct.unpack_from('<IHH', d, 8)
    if d[4:8] != b'IPL_' or size > len(d) or size < 0x20:
        return None
    d = d[:size]
    if crc == crc16(d[16:]):
        return 'CRC-16', mark, d[-4:] == b'_LPI'
    if size % 4 == 0 and struct.unpack_from('<I', d, 12)[0] == sum(struct.unpack('<%dI' % (size // 4 - 4), d[16:])) & 0xFFFFFFFF:
        return 'sum', 0, d[-4:] == b'_LPI'
    return None


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    bad = 0
    for arg in sys.argv[2:]:
        family, path = arg.split('=', 1)
        known = {rules(open(f, 'rb').read()) for f in glob.glob('%s/%s/ipl-*.bin' % (sys.argv[1], family))} - {None}
        got = rules(open(path, 'rb').read())
        ok = got in known
        bad += not ok
        print('%s: %s, the vendor has %s: %s' % (family, got, sorted(known), 'ok' if ok else 'FAILED'))
    print('%d failed' % bad)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

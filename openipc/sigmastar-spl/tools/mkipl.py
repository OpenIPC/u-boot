#!/usr/bin/env python3
"""mkipl.py RAW OUT [--header crc16|sum32] [--key MODULUS.bin | --fuse-key]

Fill in the header the boot ROM expects: the size and, from mercury6 on, a CRC-16/MODBUS of
the body, before that the sum of its 32-bit words. An image built with AUTH=1 ends in the
key the next stage is checked with: 256 bytes, zeros for the one in the fuses.

From header version 4 on, bytes 0x10-0x1F stay free (the vendor's tools put an AES IV there)
and the image ends in 12 zeros and "_LPI", inside the size and the CRC and behind the key.
--least fills the image with zeros up to a size.
The result is compared with the form of the vendor's IPLs of the family, FORMS; a header of
another form is an error.
"""
import argparse
import struct
import sys


TAIL = bytes(12) + b'_LPI'
NO_IV = b'FEDCBA9876543210'
# where the code starts, the version field (None: a word sum), the trailer, the smallest and the largest size
FORMS = {
    'infinity3': ((0x10,), None, 0, 26392, 31396),
    'infinity2m': ((0x10,), None, 0, 18624, 25696),
    'infinity6': ((0x10,), None, 0, 11872, 16736),
    'infinity6b0': ((0x10,), None, 0, 15472, 17888),
    'infinity6e': ((0x10, 0x20), None, 0, 13408, 24000),
    'infinity6c': ((0x30,), 4, 1, 22368, 36224),
    'infinity7': ((0x30,), 4, 1, 20688, 20976),
    'pioneer5': ((0x30,), 4, 1, 23072, 25072),
    'ifado': ((0x20,), 4, 1, 29488, 34544),
    'iford': ((0x20,), 4, 1, 29312, 63872),
    'ifliegen': ((0x20,), 4, 1, 21808, 58368),
    'mercury6': ((0x10, 0x20), 3, 0, 19504, 29696),
}


def check(data, family):
    """What sets the header of data apart from the family's vendor IPLs."""
    code, version, tail, least, largest = FORMS[family]
    bad = []
    branch, magic, size, flags = struct.unpack_from('<I4sHH', data)
    if branch >> 24 != 0xEA or 8 + 4 * (branch & 0xFFFFFF) not in code:
        bad.append('branch %08x' % branch)
    if magic != b'IPL_' or flags or data[15] and version:
        bad.append('magic, CID, AUTH or rollback')
    if size != len(data) or size % (16 if tail else 4):
        bad.append('size %u of %u' % (size, len(data)))
    if tail and size < least:
        bad.append('size %u, the smallest is %u' % (size, least))
    if version:
        if struct.unpack_from('<HB', data, 12) != (crc16(data[16:]), version):
            bad.append('CRC or version')
    elif struct.unpack_from('<I', data, 12)[0] != sum32(data[16:]):
        bad.append('sum')
    if tail and (data[16:32] not in (bytes(16), NO_IV) or data[-16:] != TAIL):
        bad.append('bytes 0x10-0x1F or the trailer')
    return bad, size > largest


def sum32(data):
    return sum(struct.unpack('<%dI' % (len(data) // 4), data)) & 0xFFFFFFFF


def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = crc >> 1 ^ (0xA001 if crc & 1 else 0)
    return crc


def main():
    p = argparse.ArgumentParser()
    p.add_argument('raw')
    p.add_argument('out')
    p.add_argument('--header', choices=('crc16', 'sum32'), default='crc16')
    p.add_argument('--mark', type=lambda x: int(x, 0), default=4,
                   help='the 16 bits after the CRC: 4, on mercury6 3')
    p.add_argument('--key')
    p.add_argument('--fuse-key', action='store_true')
    p.add_argument('--least', type=int, default=0)
    p.add_argument('--family', choices=FORMS, required=True)
    a = p.parse_args()
    data = bytearray(open(a.raw, 'rb').read())
    data += bytes(-len(data) % 16)
    tail = TAIL if a.header == 'crc16' and a.mark >= 4 else b''
    if a.key or a.fuse_key:
        key = open(a.key, 'rb').read() if a.key else bytes(256)
        if len(key) != 256:
            sys.exit('the key is a 2048-bit modulus')
        data = data.ljust(a.least - len(key) - 16, b'\0') + key
        tail = tail or bytes(16)
    data = data.ljust(a.least - len(tail), b'\0') + tail
    if data[4:8] != b'IPL_' or len(data) > 0xFFFF:
        sys.exit('not an IPL image, or over 64 KiB')
    struct.pack_into('<I', data, 8, len(data))
    if a.header == 'crc16':
        struct.pack_into('<HH', data, 12, crc16(data[16:]), a.mark)
    else:
        struct.pack_into('<I', data, 12, sum32(data[16:]))
    bad, big = check(data, a.family)
    if bad:
        sys.exit('%s: not the form of a vendor IPL of %s: %s' % (a.out, a.family, ', '.join(bad)))
    open(a.out, 'wb').write(data)
    print('%s: %u bytes%s' % (a.out, len(data), ', more than any vendor IPL of the family' if big else ''))


if __name__ == '__main__':
    main()

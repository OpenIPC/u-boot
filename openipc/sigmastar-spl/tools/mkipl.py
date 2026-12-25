#!/usr/bin/env python3
"""mkipl.py RAW OUT [--header crc16|sum32] [--key MODULUS.bin | --fuse-key]

Fill in the header the boot ROM expects: the size and, from mercury6 on, a CRC-16/MODBUS of
the body, before that the sum of its 32-bit words. An image built with AUTH=1 ends in the
key the next stage is checked with: 256 bytes, zeros for the one in the fuses. With mark 4
the last word is "_LPI", or the boot ROM stops with "TAIL ERR".
"""
import argparse
import struct
import sys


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
    a = p.parse_args()
    data = bytearray(open(a.raw, 'rb').read())
    data += bytes(-len(data) % 16)
    if a.key or a.fuse_key:
        key = open(a.key, 'rb').read() if a.key else bytes(256)
        if len(key) != 256:
            sys.exit('the key is a 2048-bit modulus')
        data += key
    if a.header == 'crc16' and a.mark == 4:
        data += bytes(12) + b'_LPI'
    elif a.key or a.fuse_key:
        data += bytes(16)
    if data[4:8] != b'IPL_' or len(data) > 0xFFFF:
        sys.exit('not an IPL image, or over 64 KiB')
    struct.pack_into('<I', data, 8, len(data))
    if a.header == 'crc16':
        struct.pack_into('<HH', data, 12, crc16(data[16:]), a.mark)
    else:
        struct.pack_into('<I', data, 12,
                         sum(struct.unpack('<%dI' % (len(data) // 4 - 4), data[16:])) & 0xFFFFFFFF)
    open(a.out, 'wb').write(data)
    print('%s: %u bytes' % (a.out, len(data)))


if __name__ == '__main__':
    main()

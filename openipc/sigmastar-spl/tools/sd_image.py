#!/usr/bin/env python3
"""sd_image.py OUT.img [options] FILE[=NAME]...: a card the IPL boots from.

Writes a FAT12, 16 or 32 file system with the files in its root directory. The IPL looks for
UBOOT, a uImage (and for IPL_CUST, when it is built with CHAIN_CUST).
"""
import argparse
import random
import struct
import sys

SECTOR = 512


def short_name(name):
    base, _, ext = name.upper().partition('.')
    if len(base) > 8 or len(ext) > 3 or not base:
        return None
    return base.ljust(8).encode() + ext.ljust(3).encode()


def long_entries(name, alias):
    total = 0
    for b in alias:
        total = ((total >> 1) + (total << 7) + b) & 0xFF
    u = name.encode('utf-16le') + b'\0\0'
    u += b'\xff' * (-len(u) % 26)
    parts = [u[i:i + 26] for i in range(0, len(u), 26)]
    out = b''
    for i, p in reversed(list(enumerate(parts, 1))):
        out += bytes([i | (0x40 if i == len(parts) else 0)]) + p[:10] + b'\x0f\0' + \
            bytes([total]) + p[10:22] + b'\0\0' + p[22:]
    return out


def fat_fs(size, files, bits=32, cluster=8, fragment=None, hidden=0, attr=0x20, first=b'',
           dir_pad=0):
    """files: [(name, data)]. fragment: a random.Random that scatters the clusters."""
    sectors = size // SECTOR
    reserved, roots = (32, 0) if bits == 32 else (1, 512)
    fat = 1
    while True:
        clusters = (sectors - reserved - 2 * fat - roots // 16) // cluster
        need = -(-((clusters + 2) * bits) // 8 // SECTOR)
        if need <= fat:
            break
        fat = need
    low, high = {12: (1, 4085), 16: (4085, 65525), 32: (65525, 0x0FFFFFF5)}[bits]
    if not low <= clusters < high:
        raise ValueError('%d clusters do not make FAT%d' % (clusters, bits))
    end = {12: 0xFFF, 16: 0xFFFF, 32: 0x0FFFFFFF}[bits]
    table, data = {0: end & ~7, 1: end}, {}
    free = list(range(2, clusters + 2))
    if fragment:
        head = free[:min(len(free), 60000)]
        fragment.shuffle(head)
        free[:len(head)] = head

    def store(blob, count=None):
        n = max(1, -(-len(blob) // (cluster * SECTOR)))
        chain, free[:n] = free[:n], []
        for i, c in enumerate(chain):
            data[c] = blob[i * cluster * SECTOR:(i + 1) * cluster * SECTOR]
            table[c] = chain[i + 1] if i + 1 < n else end
        return chain[0]

    entries = first
    for i in range(dir_pad):
        entries += (b'\xe5PAD%04d' % (i % 10000)).ljust(11) + bytes(21)
    for k, (name, blob) in enumerate(files):
        alias = short_name(name)
        if alias is None or name != name.upper():
            if alias is None:
                alias = (name.upper().replace('.', '')[:6].encode() + b'~%d' % (k + 1)).ljust(11)
            entries += long_entries(name, alias)
        at = store(blob) if blob else 0
        entries += alias + bytes([attr]) + bytes(8) + struct.pack('<HHHHI', at >> 16, 0, 0,
                                                                  at & 0xFFFF, len(blob))
    img = bytearray(size)
    root = store(entries) if bits == 32 else 0
    bpb = struct.pack('<HBHBHHBHHHII', SECTOR, cluster, reserved, 2, roots,
                      sectors if sectors < 0x10000 and bits != 32 else 0, 0xF8,
                      fat if bits != 32 else 0, 63, 255, hidden,
                      0 if sectors < 0x10000 and bits != 32 else sectors)
    tail = struct.pack('<BBBI11s8s', 0x80, 0, 0x29, 0x4F50454E, b'OPENIPL    ',
                       b'FAT%-5d' % bits)
    if bits == 32:
        tail = struct.pack('<IHHIHH12x', fat, 0, 0, root, 1, 6) + tail
    boot = (b'\xeb\x58\x90MSDOS5.0' + bpb + tail).ljust(510, b'\0') + b'\x55\xaa'
    img[:SECTOR] = boot
    if bits == 32:
        img[6 * SECTOR:7 * SECTOR] = boot
        info = b'RRaA'.ljust(484, b'\0') + b'rrAa' + b'\xff' * 8
        img[SECTOR:2 * SECTOR] = info.ljust(510, b'\0') + b'\x55\xaa'
    flat = bytearray(fat * SECTOR)
    for c, v in table.items():
        if bits == 12:
            at = c * 3 // 2
            old = flat[at] | flat[at + 1] << 8
            old = old & 0x000F | v << 4 if c & 1 else old & 0xF000 | v
            flat[at:at + 2] = struct.pack('<H', old)
        else:
            flat[c * bits // 8:(c + 1) * bits // 8] = v.to_bytes(bits // 8, 'little')
    for i in range(2):
        at = (reserved + i * fat) * SECTOR
        img[at:at + len(flat)] = flat
    start = reserved + 2 * fat + roots // 16
    if bits != 32:
        at = (reserved + 2 * fat) * SECTOR
        if len(entries) > roots * 32:
            raise ValueError('too many files for the root directory')
        img[at:at + len(entries)] = entries
    for c, blob in data.items():
        at = (start + (c - 2) * cluster) * SECTOR
        img[at:at + len(blob)] = blob
    return img


def mbr(size, parts):
    """parts: [(type, first sector, image)]; type 5 or 15 holds a list of logical ones."""
    img = bytearray(size)

    def entry(kind, at, n):
        return struct.pack('<B3sB3sII', 0, b'\xfe\xff\xff', kind, b'\xfe\xff\xff', at, n)

    for i, (kind, at, body) in enumerate(parts):
        if isinstance(body, list):
            for k, (t, first, sub) in enumerate(body):
                ebr = at + first
                n = len(sub) // SECTOR
                e = entry(t, 63, n)
                if k + 1 < len(body):
                    e += entry(5, body[k + 1][1], 63 + len(body[k + 1][2]) // SECTOR)
                img[ebr * SECTOR:(ebr + 1) * SECTOR] = bytes(446) + e.ljust(64, b'\0') + b'\x55\xaa'
                img[(ebr + 63) * SECTOR:(ebr + 63 + n) * SECTOR] = sub
            n = body[-1][1] + 63 + len(body[-1][2]) // SECTOR
        else:
            n = len(body) // SECTOR
            img[at * SECTOR:(at + n) * SECTOR] = body
        img[446 + 16 * i:462 + 16 * i] = entry(kind, at, n)
    img[510:512] = b'\x55\xaa'
    return img


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    p.add_argument('out')
    p.add_argument('files', nargs='+')
    p.add_argument('--size', type=int, default=64, help='MiB, default 64')
    p.add_argument('--fat', type=int, choices=(12, 16, 32), default=32)
    p.add_argument('--cluster', type=int, default=1, help='sectors a cluster, default 1')
    p.add_argument('--whole', action='store_true', help='no partition table')
    p.add_argument('--fragment', type=int, metavar='SEED')
    a = p.parse_args()
    size = a.size << 20
    files = []
    for f in a.files:
        path, _, as_name = f.partition('=')
        files.append((as_name or path.rsplit('/', 1)[-1], open(path, 'rb').read()))
    scatter = random.Random(a.fragment) if a.fragment is not None else None
    start = 0 if a.whole else 2048
    try:
        fs = fat_fs(size - start * SECTOR, files, a.fat, a.cluster, scatter, start)
    except ValueError as e:
        sys.exit(str(e))
    img = fs if a.whole else mbr(size, [({12: 1, 16: 6, 32: 12}[a.fat], start, fs)])
    open(a.out, 'wb').write(img)


if __name__ == '__main__':
    main()

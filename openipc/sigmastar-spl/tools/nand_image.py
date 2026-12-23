#!/usr/bin/env python3
"""Boot areas of SPI NAND as a programmer that skips bad blocks writes them, in every table format."""
import struct
import zlib

BLOCK, PAGE = 0x20000, 0x800
OLD_TYPES = {'IPL_CUST': 1, 'IPL': 3, 'UBOOT': 6, 'ENV': 13, 'CIS': 32}


def old_table(parts, pages=64, page=PAGE):
    """parts: (name, block, blocks, spare blocks)"""
    b = struct.pack('<6H', pages, page, pages, 1024, len(parts), 8)
    for name, block, blocks, spares in parts:
        b += struct.pack('<4H', block, blocks, OLD_TYPES[name], spares)
    b = b.ljust(0x1FC, b'\0')
    return struct.pack('<I', sum(b)) + b


def new_table(parts, device=1):
    """parts: (name, copy, backup, active, group, offset, size); iford and ifliegen: device 0"""
    recs = b''.join(struct.pack('<16s4B3I', n.encode(), c, b, a, g, at, size, device)
                    for n, c, b, a, g, at, size in parts)
    body = struct.pack('<I', len(recs)) + recs
    return b'SSTARSEMICIS0001' + struct.pack('<I', sum(body)) + body


def sni(record, bl0=2):
    r = bytearray(record[:0x200])
    r[0x2F:0x34] = bytes((bl0, 0, 0, 1, 1))
    struct.pack_into('<I', r, 0x1DC, zlib.crc32(bytes(r[:0x1DC])))
    return bytes(r)


class Chip:
    """Raw pages to write to, block by block."""

    def __init__(self, page, pages, blocks, bad=()):
        self.page, self.pages, self.bad = page, pages, set(bad)
        self.block = page * pages
        self.data = bytearray(b'\xff' * (min(blocks, 128) * self.block))

    def put(self, at, data):
        self.data[at:at + len(data)] = data

    def burn(self, at, end, data):
        """Writes over bad blocks; False if the data does not fit before end."""
        while data:
            if at >= end:
                return False
            if at // self.block in self.bad:
                at = (at // self.block + 1) * self.block
                continue
            n = min(self.block - at % self.block, len(data))
            self.put(at, data[:n])
            at, data = at + n, data[n:]
        return True


def named(chip, record, records, table, images, layout):
    """infinity6c: records and the table in blocks 0-9; each group is one stream over bad blocks."""
    own = record + b'\xff' * (chip.page - len(record)) + table
    odd = own.ljust(2 * chip.page, b'\xff') + records
    for block in range(10):
        if block not in chip.bad:
            chip.put(block * chip.block, own[:0x200] if not block & 1 else odd)
    for copy in {c for _, c, *_ in layout}:
        run = [(n, at, size) for n, c, _b, _a, g, at, size in layout if c == copy and n in images]
        first, last = run[0][1], run[-1][1] + run[-1][2]
        stream = bytearray(b'\xff' * (last - first))
        for name, at, _size in run:
            img = images[name, copy] if (name, copy) in images else images[name]
            stream[at - first:at - first + len(img)] = img
        chip.burn(first, last, bytes(stream).rstrip(b'\xff'))
    return chip


def numbered(chip, record, records, table, images, layout):
    """infinity6 to mercury6: record and table in even blocks, each image over its spare blocks."""
    page = record[:chip.page].ljust(chip.page, b'\xff') + table
    for block in range(0, 10):
        if block not in chip.bad and (layout[0][0] != 'CIS' or block < layout[0][2]):
            chip.put(block * chip.block, page.ljust(2 * chip.page, b'\xff') + records)
    seen = {}
    for name, block, blocks, spares in layout:
        if name in images:
            n = seen[name] = seen.get(name, -1) + 1
            img = images[name, n] if (name, n) in images else images[name]
            chip.burn(block * chip.block, (block + blocks + spares) * chip.block, img)
    return chip

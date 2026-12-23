#!/usr/bin/env python3
"""src/store/fat.c natively, with the address and undefined behaviour sanitizers.

Images from sd_image.py and from mkfs.fat, whole and scattered files, every cluster size,
partition tables, then thousands of damaged ones.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

from sd_image import SECTOR, fat_fs, mbr

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = random.Random(1).randbytes(500123)


def add_file(fs, name, data, scatter):
    """Put a file in an empty mkfs.fat file system."""
    bps, spc, rsvd, nfat, roots, t16, _, f16 = struct.unpack_from('<HBHBHHBH', fs, 11)
    total = t16 or struct.unpack_from('<I', fs, 32)[0]
    fatsz = f16 or struct.unpack_from('<I', fs, 36)[0]
    start = rsvd + nfat * fatsz + roots // 16
    count = (total - start) // spc
    bits = 32 if not f16 else 12 if count < 4085 else 16
    n = -(-len(data) // (spc * SECTOR))
    free = list(range(10, count + 2))
    if scatter:
        random.Random(4).shuffle(free)
    chain = free[:n]
    for i, c in enumerate(chain):
        v = chain[i + 1] if i + 1 < n else 0x0FFFFFFF & (1 << bits) - 1
        for k in range(nfat):
            base = (rsvd + k * fatsz) * SECTOR
            if bits == 12:
                at = base + c * 3 // 2
                old, = struct.unpack_from('<H', fs, at)
                struct.pack_into('<H', fs, at, old & 0xF | v << 4 if c & 1 else old & 0xF000 | v)
            else:
                fs[base + c * bits // 8:base + (c + 1) * bits // 8] = v.to_bytes(bits // 8, 'little')
        at = (start + (c - 2) * spc) * SECTOR
        part = data[i * spc * SECTOR:(i + 1) * spc * SECTOR]
        fs[at:at + len(part)] = part
    root = start - roots // 16
    if bits == 32:
        fs[SECTOR + 488:SECTOR + 492] = b'\xff' * 4
        root = start + (struct.unpack_from('<I', fs, 44)[0] - 2) * spc
    at = root * SECTOR
    while fs[at]:
        at += 32
    fs[at:at + 32] = name.ljust(11).encode() + b'\x20' + bytes(8) + \
        struct.pack('<HHHHI', chain[0] >> 16, 0, 0, chain[0] & 0xFFFF, len(data))
    return bits


def cases(tmp):
    other = [('README.TXT', b'x' * 900), ('A long file name.bin', b'y' * 5000)]
    late = [('IPL_CUST', b'c' * 3000), ('UBOOT', DATA)]
    for bits, mib, cl in ((12, 1, 1), (12, 12, 8), (16, 8, 1), (16, 128, 8), (16, 200, 64),
                          (32, 40, 1), (32, 300, 8)):
        for how in ('plain', 'scattered'):
            fr = random.Random(bits + cl) if how == 'scattered' else None
            fs = fat_fs(mib << 20, other + late, bits, cl, fr, 0, dir_pad=200)
            yield 'FAT%d x%d %s superfloppy' % (bits, cl, how), fs, 0
            yield 'FAT%d x%d %s MBR' % (bits, cl, how), \
                mbr((mib + 1) << 20, [({12: 1, 16: 6, 32: 12}[bits], 2048, fs)]), 0
    a = fat_fs(4 << 20, other, 12, 4)
    b = fat_fs(16 << 20, other + late, 16, 4, random.Random(2))
    yield 'second partition', mbr(24 << 20, [(6, 2048, a), (6, 12000, b)]), 0
    yield 'behind a foreign one', mbr(24 << 20, [(0x83, 64, bytes(SECTOR * 100)), (6, 2048, b)]), 0
    yield 'second logical one', mbr(48 << 20, [(6, 2048, a), (15, 12288, [(6, 0, a), (6, 10000, b)])]), 0
    yield 'lower-case long name', fat_fs(8 << 20, [('Uboot', DATA)], 16, 2), 0
    yield 'no such file', fat_fs(8 << 20, other, 16, 2), -1
    yield 'a longer name only', fat_fs(8 << 20, [('UBOOT.BIN', DATA), ('UBOOT1', DATA)], 16, 2), -1
    yield 'a label and a directory', fat_fs(8 << 20, [('UBOOT', DATA)], 16, 2, attr=0x10), -1
    yield 'an empty file', fat_fs(8 << 20, [('UBOOT', b'')], 16, 2), -1
    yield 'no table', bytes(1 << 20), -1
    fs = fat_fs(8 << 20, [('UBOOT', DATA)], 16, 2)
    fat = SECTOR * struct.unpack_from('<H', fs, 14)[0]
    fs[fat + 2 * 50:fat + 2 * 51] = b'\xff\xff'
    yield 'a chain that ends early', fs, -2
    fs = fat_fs(8 << 20, [('UBOOT', DATA)], 16, 2)
    fs[fat + 2 * 50:fat + 2 * 51] = struct.pack('<H', 20)
    yield 'a chain that loops', fs, -3
    for bits, mib, spc in ((12, 4, 2), (16, 64, 4), (32, 64, 1), (32, 600, 8)):
        for scatter in (0, 1):
            path = os.path.join(tmp, 'mkfs')
            if os.path.exists(path):
                os.remove(path)
            tool = next((x for x in ('/usr/sbin/mkfs.fat', '/sbin/mkfs.fat') if os.path.exists(x)), None)
            if not tool:
                return
            subprocess.run([tool, '-C', '-F', str(bits), '-s', str(spc), '-n', 'UBOOT', path,
                            str(mib << 10)], check=True, stdout=subprocess.DEVNULL)
            fs = bytearray(open(path, 'rb').read())
            made = add_file(fs, 'UBOOT', DATA, scatter)
            open(path, 'wb').write(fs)
            check = subprocess.run([tool.replace('mkfs', 'fsck'), '-n', path], capture_output=True)
            if made != bits or check.returncode:
                sys.exit('the mkfs.fat image is not right: %s' % check.stdout.decode())
            yield 'mkfs.fat -F %d -s %d%s' % (bits, spc, ', scattered' if scatter else ''), fs, 0


def main():
    bad = n = 0
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(8) as pool:
        exe, want = os.path.join(tmp, 'fat'), os.path.join(tmp, 'want')
        subprocess.run(['gcc', '-g', '-O1', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all', '-Isrc/include', 'tools/sd_fat_test.c',
                        'src/store/fat.c', '-o', exe], check=True, cwd=ROOT)
        open(want, 'wb').write(DATA)

        def run(job):
            title, path, result, rounds = job
            r = subprocess.run([exe, path, 'UBOOT', want] + ([str(rounds)] if rounds else []),
                               capture_output=True, text=True)
            ok = r.returncode == 0 if rounds else r.stdout.strip() == str(result)
            return title, ok, (r.stdout + r.stderr[-1500:]).strip()

        jobs = []
        for title, img, result in cases(tmp):
            path = os.path.join(tmp, '%d.img' % len(jobs))
            open(path, 'wb').write(img)
            jobs.append((title, path, result, 0))
            if len(img) <= 48 << 20 and result == 0:
                jobs.append((title + ', damaged', path, 0, 400))
        for title, ok, said in pool.map(run, jobs):
            n += 1
            bad += not ok
            if not ok or '-v' in sys.argv:
                print(title, 'ok' if ok else 'FAILED', said)
    print('%d images and damage runs: %d failed' % (n, bad))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

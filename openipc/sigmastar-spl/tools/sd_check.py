#!/usr/bin/env python3
"""sd_check.py VENDOR_DIR [family...]: our SD driver against each family's vendor IPL_CUST.

Both run in Unicorn with a card behind the registers (sd_model.py). Compared in order, up to
the first block read: writes that change a clock, pad or power register, every write to the
host, card commands, and waits over 20 us. Then ours alone loads a file from every kind of
card and file system.
"""
import argparse
import os
import random
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor

from sd_image import fat_fs, mbr
from sd_model import DRAM, RIU, Bench, Card, bank, name

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STRAP = 0x1F0071C0
# image, base, host, straps, card detect, and for some the loader's address and its buffer pointer
VENDOR = {
    'infinity3': ('infinity3/cust-03062cb7.bin', 0x23C00000, 0x1410, {}, (0xF, 0x47, 4)),
    'infinity6': ('infinity6/cust-1c9bd1e4.bin', 0x23C00000, 0x1410, {0x1F001C7C: 0x4400},
                  (0xF, 0x47, 4)),
    'infinity6e': ('infinity6e/cust-6ea76e68.bin', 0x23C00000, 0x1413, {STRAP: 0x20},
                   (0x103C, 0x11, 1)),
    'infinity6c': ('infinity6c/cust-bef8a79a.bin', 0x23400000, 0x1413, {STRAP: 0x20},
                   (0x103E, 0x06, 1)),
    'pioneer5': ('pioneer5/cust-fce823c8.bin', 0x23C00000, 0x1413, {STRAP: 0x20},
                 (0x103C, 0x0B, 1)),
    'ifliegen': ('ifliegen/cust-7a4aae69.bin', 0x22400000, 0x1413, {STRAP: 0x20},
                 (0x103E, 0x16, 1), 0x22403190, 0x224206E0),
    'iford': ('iford/cust-584aa9da.bin', 0x22400000, 0x1413, {STRAP: 0x20},
              (0x103E, 0x14, 1), 0x2240228C, 0x224206E8),
}
# no vendor loader reads SD there
OURS_ONLY = {
    'infinity2m': (0x1410, (0xF, 0x47, 4)),
    'infinity6b0': (0x1413, (0xF, 0x47, 4)),
    'ifado': (0x1413, (0x103E, 0x16, 1)),
    'mercury6': (0x1413, (0x103E, 0x00, 1)),
}
# the vendor leaves DMA where the ROM has set it, SRAM after a start from a card
NO_BOOT_CLEAR = 'infinity3', 'infinity6'
PLATFORM = (0x101E, 0x103C, 0x103E, 0x1038, 0x1133, 0x000E, 0x000F, 0x003F, 0x1419)
BASE, FILE = 0x23200000, 0x23A00000
CFLAGS = '-std=gnu11 -Os -Wall -Wextra -Werror -march=armv7-a -mthumb -mfloat-abi=soft ' \
         '-ffreestanding -fno-pic -fno-stack-protector -fno-tree-loop-distribute-patterns ' \
         '-mno-unaligned-access -ffunction-sections -nostdlib -static -no-pie ' \
         '-Wl,--gc-sections -Wl,--build-id=none -Wl,--no-warn-rwx-segments'.split()
SOURCES = 'tools/sd_test.c src/store/sdmmc.c src/store/sd_host.c src/store/fat.c ' \
          'src/common/bus.c src/common/console.c src/common/libc.c'.split()
PARTS = {
    'sd_store': SOURCES,
    'emmc_store': [x.replace('sdmmc', 'emmc') for x in SOURCES if 'fat.c' not in x],
    'usb_store': [x.replace('sdmmc', 'usb') for x in SOURCES if 'fat' not in x and 'host' not in x],
}
LDS = '''ENTRY(test)
SECTIONS { . = %#x; .text : { *(.first) *(.text*) *(.rodata*) }
.data : { *(.data*) } .bss : { *(.bss*) *(COMMON) } }'''


def build(family, out, cross, entry='test', store='sd_store'):
    lds, elf, image = (os.path.join(out, family + x) for x in ('.lds', '.elf', '.bin'))
    open(lds, 'w').write(LDS % BASE)
    subprocess.run([cross + 'gcc'] + CFLAGS + ['-Isrc/include', '-Isrc/soc/infinity6c', '-T', lds,
                    '-Wl,-e,' + entry, '-Wl,-u,' + entry, '-Wl,-u,' + store]
                   + PARTS[store] + ['src/store/slot_%s.c' % family, '-o', elf], check=True, cwd=ROOT)
    subprocess.run([cross + 'objcopy', '-O', 'binary', elf, image], check=True)
    syms = subprocess.run([cross + 'nm', elf], check=True, capture_output=True, text=True).stdout
    at = [int(x.split()[0], 16) for x in syms.splitlines() if x.endswith(' ' + store)][0]
    return open(image, 'rb').read(), at


class First(Card):
    """Stops the code at its first block read."""

    def command(self, idx, arg):
        r = super().command(idx, arg)
        if idx in (17, 18) and self.bench:
            self.bench.err = 'read'
            self.bench.u.emu_stop()
        return r


def background(seed, straps):
    pick = random.Random(seed)
    value = {0: lambda: 0, 1: lambda: 0xFFFF}.get(seed, lambda: pick.getrandbits(16))
    regs = {bank(b, n): value() for b in PLATFORM for n in range(128)}
    return {**regs, **straps}


def run_ours(image, store, host, detect, card, regs, file='UBOOT', limit=400_000_000,
             stuck=0):
    b, n, m = detect
    x = Bench(image, BASE, card, host, regs, detect=(bank(b, n), m), limit=limit)
    x.stuck = stuck
    if isinstance(card, First):
        card.bench = x
    x.u.mem_write(0x23300000, file.encode() + b'\0')
    x.run(BASE | 1, sp=0x23380000, args=(0x23300100, store, 0x23300000, FILE), cpsr=0x1F3,
          back=0x233F0000)
    x.result = struct.unpack('<iiiII', x.u.mem_read(0x23300100, 20))
    return x


def run_vendor(root, family, card, regs):
    v = VENDOR[family]
    f, base, host, _, (b, n, m) = v[:5]
    x = Bench(open(os.path.join(root, f), 'rb').read(), base, card, host, regs,
              detect=(bank(b, n), m), limit=30_000_000)
    if card:
        card.bench = x
    if len(v) > 5:
        x.u.mem_write(0x22420000, bytes(0x20000))
        x.u.mem_write(v[6], struct.pack('<I', 0x23000000))
        return x.run(v[5] | 1, sp=0x2243DFF0, args=(1, 0, 0, 100000), cpsr=0x1F3, back=0x2243F000)
    return x.run()


def story(x, regs):
    """What the comparison sees of a run."""
    seen, out, last = dict(regs), [], 0
    for t, kind, a, b, c in x.log:
        if t - last > 20:
            out.append(('wait', t - last))
        last = t
        if kind == 'C':
            out.append(('command', a, b, c))
        elif kind == 'E':
            out.append(('error', a))
        elif (a - RIU) >> 9 in PLATFORM or x.host <= a < x.host + 0x200:
            mine = x.host <= a < x.host + 0x200 and a - x.host != 0xDC
            if a - x.host in (0x0C, 0x10):
                b = 'DMA address'
            if mine or seen.get(a) != b:
                w = ('write', name(a), b)
                if out and out[-1][:2] == w[:2]:
                    out[-1] = w
                elif not mine or not out or out[-1] != w:
                    out.append(w)
            seen[a] = b
    return out


def differ(v, o):
    for i in range(max(len(v), len(o))):
        a, b = (s[i] if i < len(s) else None for s in (v, o))
        if a and b and a[0] == b[0] == 'wait' and abs(a[1] - b[1]) < 5 + a[1] * 0.03:
            continue
        if a != b:
            return i, v[max(0, i - 2):i + 3], o[max(0, i - 2):i + 3]
    return None


def payload(n, seed=7):
    return random.Random(seed).randbytes(n)


def card_of(kind, cls=Card, **k):
    fs = fat_fs(40 << 20, [('IPL', payload(3000, 1)), ('UBOOT', payload(100004)),
                           ('IPL_CUST', payload(18000, 2))], 32, 1, None, 2048)
    return cls(mbr(41 << 20, [(12, 2048, fs)]), kind, **k)


class Deaf(Card):
    """Stops at CMD12, but the answer is lost."""

    def command(self, idx, arg):
        r = super().command(idx, arg)
        return None if idx == 12 else r


class FirstOf(First):
    bench = None


def compare(job):
    root, family, image, store, seed, kind = job
    v = VENDOR[family]
    regs = background(seed, v[3])
    wide = kind != 'narrow'
    # the commands stay short of the read; the vendor never sends CMD16
    mk = (lambda: None) if kind == 'none' else \
        lambda: card_of('sdhc' if kind in ('narrow', 'mute') else kind, FirstOf, wide=wide,
                        mute=(8, 55) if kind == 'mute' else ())
    a, b = run_vendor(root, family, mk(), regs), run_ours(image, store, v[2], v[4], mk(), regs)
    ours = story(b, regs)
    if family in NO_BOOT_CLEAR:
        ours = [e for e in ours if e != ('write', name(bank(v[2], 0x37)), 0)]
    return family, seed, kind, story(a, regs), ours, a.err, b.err


def load(job):
    family, image, store, host, detect, what = job
    data = payload(300001)
    files = [('NOTES.TXT', payload(700, 3)), ('UBOOT', data), ('IPL_CUST', payload(18000, 2))]
    kind, bits, how = what
    if 'one file' in how:
        files[1:] = [('IPL', payload(0x20000, 4) + data)]
    size = {12: 4, 16: 32, 32: 40}[bits] << 20
    fs = fat_fs(size, files, bits, {12: 4, 16: 4, 32: 1}[bits],
                random.Random(5) if 'scattered' in how else None,
                0 if 'whole' in how else 2048, dir_pad=300 if bits == 32 else 100)
    img = fs if 'whole' in how else mbr(size + (1 << 20), [(6, 2048, fs)])
    k = {'bad': {5000: 1, 2600: 2}} if 'retry' in how else {}
    c = (Deaf if 'CMD12' in how else Card)(bytes(img), kind, **k)
    regs = {bank(host, 0x37): 7} if 'ROM card' in how else {}
    x = run_ours(image, store, host, detect, c, background(0, regs),
                 stuck='no reset' in how)
    got = bytes(x.u.mem_read(FILE, len(data)))
    ok = x.err == 'back' and x.result[:3] == (0, 0, 0) and x.result[4] == len(data) and \
        got == data and not c.faults and not any(e[1] == 'E' for e in x.log)
    return family, what, ok, (x.err, x.result, c.faults, x.uart.decode('latin1'), x.us)


FAULTS = {
    'no card': None,
    'silent card': dict(mute=range(64)),
    'never ready': dict(busy=10 ** 9),
    'dies at CMD2': dict(mute=(2,)),
    'dies at CMD7': dict(mute=(7,)),
    'no CMD17': dict(mute=(17,)),
    'dies while reading': dict(dead_after=20),
    'bad sector 0': dict(bad={0: 99}),
    'bad sector in the file': dict(bad={2048 + 32 + 2 * 630 + 60: 99}),
}


def fault(job):
    family, image, store, host, detect, what = job
    k = FAULTS[what]
    x = run_ours(image, store, host, detect, k if k is None else card_of('sdhc', **k),
                 background(0, {}))
    r = x.result
    return family, what, x.err == 'back' and (r[0] or r[1] < 0 or r[2]) and x.us < 12e6, \
        (x.err, r, x.uart.decode('latin1'), x.us)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    p.add_argument('vendor')
    p.add_argument('family', nargs='*')
    p.add_argument('--cross', default='arm-linux-gnueabihf-')
    p.add_argument('-j', type=int, default=8)
    p.add_argument('-v', action='store_true')
    a = p.parse_args()
    every = a.family or list(VENDOR) + list(OURS_ONLY)
    bad = 0
    with tempfile.TemporaryDirectory() as out, ProcessPoolExecutor(a.j) as pool:
        built = {f: build(f, out, a.cross) for f in every}
        jobs = [(a.vendor, f, *built[f], seed, kind) for f in every if f in VENDOR
                for seed, kind in [(0, 'sdhc'), (1, 'sdhc'), (2, 'sdhc'), (3, 'sdhc'),
                                   (4, 'narrow'), (5, 'none')]
                if kind != 'none' or len(VENDOR[f]) == 5]
        n = waits = events = 0
        for f, seed, kind, v, o, ve, oe in pool.map(compare, jobs):
            # with no card the vendor goes on to other devices
            d = differ(v[:len(o)] if kind == 'none' else v, o)
            n += 1
            events += len(v)
            if d or kind != 'none' and (ve, oe) != ('read', 'read'):
                bad += 1
                print('%s seed %d %s: vendor %s, ours %s' % (f, seed, kind, ve, oe))
                if d:
                    print('  event %d\n    vendor %s\n    ours   %s' % d)
        print('%d runs against the vendor, %d events: %d differ' % (n, events, bad))
        where = {f: (VENDOR[f][2], VENDOR[f][4]) if f in VENDOR else OURS_ONLY[f] for f in every}
        jobs = [(f, *built[f], *where[f], w) for f in every
                for w in ([('sdhc', 32, 'mbr'), ('sdhc', 32, 'mbr ROM card'),
                           ('sdhc', 32, 'mbr one file ROM card')] if f != every[0] else
                          [('sdhc', 32, 'mbr'), ('sdhc', 32, 'mbr ROM card'),
                           ('sdhc', 32, 'mbr one file ROM card'), ('sdhc', 32, 'whole scattered'),
                           ('sdsc', 16, 'mbr scattered'), ('sdv1', 12, 'whole'),
                           ('sdv1', 16, 'whole scattered'), ('sdhc', 32, 'mbr retry'), ('sdhc', 32, 'mbr no CMD12'),
                           ('sdhc', 32, 'mbr no reset'),
                           ('sdsc', 12, 'mbr scattered retry')])]
        lost = 0
        for f, w, ok, info in pool.map(load, jobs):
            if not ok or a.v:
                print(f, w, ok, info)
            lost += not ok
        print('%d loads: %d failed' % (len(jobs), lost))
        jobs = [(every[0], *built[every[0]], *where[every[0]], w) for w in FAULTS]
        stuck = 0
        for f, w, ok, info in pool.map(fault, jobs):
            if not ok or a.v:
                print(f, w, ok, info)
            stuck += not ok
        print('%d faults: %d not handled' % (len(jobs), stuck))
    sys.exit(bool(bad or lost or stuck))


if __name__ == '__main__':
    main()

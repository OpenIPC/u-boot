#!/usr/bin/env python3
"""infinity6_boot.py --qemu QEMU --port PORT MACHINE=NOR.bin=IPL.bin[=BOND,...] ...

handoff.py for the infinity6 family's machines, over package straps, then the board with
our IPL up to U-Boot's prompt. NOR.bin is OpenIPC's boot image, of any length. With --nand
it is the SPI NAND one and IPL.bin made with NAND=1 PARTS=1, also over bad blocks.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import handoff

SIZE = 8 << 20
PAGE, SPARE, BLOCK, NAND_BLOCKS = 2048, 64, 0x20000, 1024
# leftovers of the last BDMA transfer; infinity6's SDK IPL copies with the CPU, two later ones do not
EXPECTED = {'1002.%02x' % i for i in range(1, 10)}
# FSP command and answer buffers, BDMA's high address words, the mailbox written as 16 bits,
# the read mode, which U-Boot's driver sets before every read
NAND_LEFT = {'0016.%02x' % i for i in range(0x60, 0x6C)} | {'1002.1a', '1002.1b', '1004.02',
                                                            '0017.72', '0017.7d'}
# infinity6b0's NAND path writes the clock's 0x10, 0x50 to the bank's first byte by mistake
STRAY = ('000e.00', [0x50, None, None, None], [None] * 4)
# RAO/WI on the Cortex-A7, a plain bit in QEMU
SCTLR_Z = 0x800


def ours(stock, ipl):
    return ipl + b'\xff' * (0x9000 - len(ipl)) + stock[0x9000:0x10000] + \
        b'\xff' * 0x10000 + stock[0x20000:]


def uboot_at(stock, at):
    n = int.from_bytes(stock[at + 12:at + 16], 'big')
    return handoff.lzma.decompress(stock[at + 64:at + 64 + n])


def raw(stock, ipl, bad=()):
    """Pages with their spare; the boot stages after a bad block move up by one."""
    blocks = [stock[a:a + BLOCK] for a in range(0, 6 * BLOCK, BLOCK)]
    if ipl:
        blocks[1:3] = [ipl.ljust(BLOCK, b'\xff'), b'\xff' * BLOCK]
    for b in bad:
        blocks.insert(b, b'\0' * BLOCK)
    out = bytearray()
    for i, b in enumerate(blocks[:6] + [b'\xff' * BLOCK] * (NAND_BLOCKS - 6)):
        for a in range(0, BLOCK, PAGE):
            out += b[a:a + PAGE] + (b'\0' if i in bad else b'\xff') * SPARE
    return bytes(out)


def compare(qemu, machine, stock, changed, uboot, port, more=()):
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(2) as ex:
        v, o = ex.map(lambda x: handoff.run(qemu, machine, x[0], tmp, x[1], x[2], len(uboot)),
                      [(stock, 'vendor', port), (changed, 'ours', port + 1)])
    bad = [] if v[0] and v[2] == uboot == o[2] else ['U-Boot in DRAM']
    for r in sorted(set(v[0]) | set(o[0])):
        x, y = (int(s[0].get(r, '-1'), 16) for s in (v, o))
        if r == 'SCTLR_EL1_S':
            x, y = x | SCTLR_Z, y | SCTLR_Z
        if x != y:
            bad.append('%s %x/%x' % (r, x, y))
    regs = sorted({x & ~3 for x in set(v[1]) | set(o[1])})
    left = set()
    for x in regs:
        pv, po = ([s[1].get(x + i) for i in range(4)] for s in (v, o))
        if pv != po:
            started = handoff.name(x) == '1002.00' and pv == [None] * 4 and po[:2] == [1, 0]
            if handoff.name(x) in EXPECTED or started or handoff.name(x) in more or \
                    more and (handoff.name(x), pv, po) == STRAY:
                left.add(handoff.name(x))
            else:
                bad.append('%s %s/%s' % (handoff.name(x), pv, po))
    print('%s: %u CPU registers, %u peripheral registers, %u bytes of U-Boot, %u differences%s'
          '; left by the last transfer: %s' %
          (machine, len(v[0]), len(regs), len(uboot), len(bad), ''.join('\n  ' + x for x in bad),
           ' '.join(sorted(left))))
    return bool(bad)


def prompt(qemu, machine, nor):
    with tempfile.TemporaryDirectory() as tmp:
        flash = os.path.join(tmp, 'nor')
        open(flash, 'wb').write(nor)
        q = subprocess.Popen([qemu, '-M', '%s,flash-file=%s' % (machine, flash), '-display',
                              'none', '-serial', 'stdio', '-monitor', 'none', '-nic', 'none'],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.DEVNULL)
        os.set_blocking(q.stdout.fileno(), False)
        out, end, sent = b'', time.time() + 25, 0
        while time.time() < end:
            out += q.stdout.read() or b''
            if b'stop autoboot' in out and sent < time.time() - 0.3:
                q.stdin.write(b'\x03')
                q.stdin.flush()
                sent = time.time()
            if b'HALT' in out or re.search(rb'\n[\w-]* ?[#>] ?$', out):
                break
            time.sleep(0.05)
        q.kill()
        q.wait()
    ok = bool(re.search(rb'\n[\w-]* ?[#>] ?$', out))
    text = out.decode('latin1')
    print('%s: %s; DRAM: %s' % (machine, 'U-Boot prompt %r' % text.split('\n')[-1] if ok else
                                'no prompt:\n' + text[-600:],
                                ''.join(re.findall(r'DRAM: +(.*)', text)).strip()))
    return not ok


def main():
    p = argparse.ArgumentParser()
    p.add_argument('boards', nargs='+')
    p.add_argument('--qemu', required=True)
    p.add_argument('--port', type=int, default=46240)
    p.add_argument('--nand', action='store_true')
    a = p.parse_args()
    failed = 0
    for b in a.boards:
        machine, flash, ipl, *bonds = b.split('=')
        stock = open(flash, 'rb').read().ljust(SIZE, b'\xff')
        ipl = open(ipl, 'rb').read()
        for bond in bonds[0].split(',') if bonds else ['0x05']:
            m = '%s,bond=%s' % (machine, bond)
            if not a.nand:
                changed = ours(stock, ipl)
                failed += compare(a.qemu, m, stock, changed, uboot_at(stock, 0x20000), a.port)
                continue
            for bad in ((), (5,)):
                print('bad blocks:', *bad or ('none',), end='; ')
                failed += compare(a.qemu, m, raw(stock, b'', bad), raw(stock, ipl, bad),
                                  uboot_at(stock, 3 * BLOCK), a.port, NAND_LEFT)
            # the vendor's stages do not get past these
            for bad in ((3,), (4,)):
                print('bad blocks:', *bad, end='; ')
                failed += prompt(a.qemu, m, raw(stock, ipl, bad))
            changed = raw(stock, ipl)
        failed += prompt(a.qemu, m, changed)
    print('%u failures' % failed)
    sys.exit(bool(failed))


if __name__ == '__main__':
    main()

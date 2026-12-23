#!/usr/bin/env python3
"""iford_stores.py --nor NOR.bin --nand NAND.bin --qemu QEMU [--out DIR] [-k REGEX] [-v]

Boots openipl from SPI NAND, an SD card and eMMC, each built with its option, and checks where
U-Boot came from. NOR.bin and NAND.bin are OpenIPC's boot images for ssc029a. NAND and SD run
in QEMU up to U-Boot's prompt; QEMU has no eMMC here: that runs in Unicorn, with the boot
partition's data handed over by the model.
"""
import argparse
import lzma
import os
import re
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from unicorn import UC_HOOK_CODE  # noqa: E402
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,  # noqa: E402
                               UC_ARM_REG_R3)

from compare import symbols  # noqa: E402
from iford_bootcheck import IPL_ROOM, UBOOT, UBOOT_AT  # noqa: E402
from profiles import iford as p  # noqa: E402
from sd_image import fat_fs, mbr  # noqa: E402
from sd_qemu import run  # noqa: E402

PAGE, SPARE, CHIP = 0x800, 0x40, 0x8000000
N_START = 0x20000
MMC_BUF = 0x22000000
PROMPT = 'OpenIPC # '


def build(out, name):
    d = os.path.join(out, name)
    subprocess.run(['make', '--no-print-directory', '-C', os.path.dirname(sys.path[0]), 'SOC=ssc029a',
                    'OUT=' + d, 'CONFIG=%s=1' % name.upper()], check=True, stdout=subprocess.DEVNULL)
    return open(d + '/ipl.bin', 'rb').read(), symbols(d + '/ipl.elf')


def raw_nand(data):
    data = data.ljust(CHIP, b'\xff')
    return b''.join(data[i:i + PAGE] + b'\xff' * SPARE for i in range(0, CHIP, PAGE))


def damaged(data, at):
    return data[:at] + bytes([data[at] ^ 1]) + data[at + 1:]


def nand_cases(nand, ipl):
    at = nand.index(b'\xeaIPL_', N_START) - 3
    uboot = nand.index(struct.pack('>I', 0x27051956), N_START)
    room = nand.index(b'\xeaIPLN', at) - 3 - at
    assert len(ipl) <= room
    good = nand[:at] + ipl.ljust(room, b'\xff') + nand[at + room:]
    alone = good[:at + room] + b'\xff' * (uboot - at - room) + good[uboot:]
    return [('NAND', good, True, 'in the table'),
            ('NAND, no IPL_CUST and OP-TEE', alone, True, ''),
            ('NAND, damaged U-Boot', damaged(good, uboot + 0x100), False, '')]


def card(name, data):
    return bytes(mbr(64 << 20, [(12, 2048, fat_fs(63 << 20, [(name, data)], 32, 1, None, 2048))]))


def sd_cases(nor, ub, ipl):
    good = ipl.ljust(IPL_ROOM, b'\xff') + nor[IPL_ROOM:]
    empty = ipl.ljust(len(nor), b'\xff')
    return [('SD, blank flash', empty, card('UBOOT', ub), True, 'UBOOT on the card'),
            ('SD before flash', good, card('UBOOT', ub), True, 'UBOOT on the card'),
            ('damaged card, good flash', good, card('UBOOT', damaged(ub, 0x100)), True, 'UBOOT on the card'),
            ('no card, good flash', good, None, True, ''),
            ('no card, blank flash', empty, None, False, '')]


def emmc(nor, ub, ipl, sym):
    def back(u, *_):
        u.reg_write(UC_ARM_REG_R0, 0)
        u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR))

    at = nor.index(b'\xeaIPLN') - 3
    cust = nor[at:at + (struct.unpack_from('<I', nor, at + 8)[0] & 0xFFFFFF)]
    bad = 0
    for name, stages, want in (('eMMC', (cust, ub), 'U-Boot'), ('eMMC, no IPL_CUST', (ub,), 'U-Boot'),
                               ('eMMC, damaged U-Boot', (cust, damaged(ub, 0x100)), 'halt')):
        data = (ipl + b''.join(stages)).ljust(1536 * 512, b'\xff')
        s = p.Soc(ipl, bond=0x20, dram_mb=256, strap=0x408, nor=p.chip(b''), delay={sym['delay_ticks']: 1})

        def job(u, *_):
            if u.reg_read(UC_ARM_REG_R3) == MMC_BUF:
                u.mem_write(MMC_BUF, data)
            back(u)
        for f, h in (('sd_job', job), ('sd_reset', back)):
            s.u.hook_add(UC_HOOK_CODE, h, begin=sym[f] & ~1, end=sym[f] & ~1)
        s.boot(sym['entry'], stops={UBOOT: 'U-Boot'}, light=sym['ddr_done'], limit=30_000_000)
        plain = lzma.decompress(ub[64:])
        ok = s.err == want and (want != 'U-Boot' or bytes(s.u.mem_read(UBOOT, len(plain))) == plain)
        bad += not ok
        print('%s: %s' % (name, 'ok' if ok else 'FAILED %s %r' % (s.err, s.uart[-300:])))
    return bad


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    a.add_argument('--nor', required=True)
    a.add_argument('--nand', required=True)
    a.add_argument('--qemu', default='qemu-system-arm')
    a.add_argument('--out', default='build/iford-stores')
    a.add_argument('--jobs', type=int, default=3)
    a.add_argument('-k', default='')
    a.add_argument('-v', action='store_true')
    a = a.parse_args()
    a.out = os.path.abspath(a.out)
    nor, nand = (open(x, 'rb').read() for x in (a.nor, a.nand))
    nor = nor.ljust(0x1000000, b'\xff')
    ub = nor[UBOOT_AT:UBOOT_AT + 64 + struct.unpack_from('>I', nor, UBOOT_AT + 12)[0]]
    images = {n: build(a.out, n) for n in ('nand', 'sd', 'emmc')}
    jobs = [(n, raw_nand(d), None, up, say) for n, d, up, say in nand_cases(nand, images['nand'][0])]
    jobs += sd_cases(nor, ub, images['sd'][0])
    jobs = [j for j in jobs if re.search(a.k, j[0])]

    def one(job):
        name, flash, cd, up, say = job
        with tempfile.NamedTemporaryFile() as f:
            f.write(flash)
            f.flush()
            text = run(a.qemu, ['-M', 'ssc029a,flash-file=' + f.name], cd, (0,),
                       re.escape(PROMPT.encode()) + rb'|\[HALT\]', 100, True)
        return (PROMPT in text) == up and ('[HALT]' in text) != up and say in text, text
    bad = 0
    with ThreadPoolExecutor(a.jobs) as ex:
        for j, (ok, text) in zip(jobs, ex.map(one, jobs)):
            bad += not ok
            print('%s: %s' % (j[0], 'ok' if ok else 'FAILED ' + repr(text[-500:])), flush=True)
            if a.v:
                print(text)
    if re.search(a.k, 'eMMC'):
        bad += emmc(nor, ub, *images['emmc'])
    print('%d failed' % bad)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

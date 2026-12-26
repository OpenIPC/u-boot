#!/usr/bin/env python3
"""ifliegen_stores.py --nor NOR.bin --nand NAND.bin --qemu QEMU [--out DIR] [-k REGEX] [-v]

Boots openipl from SPI NAND, an SD card and eMMC, each built with its option, and checks where
U-Boot and TF-A came from. NOR.bin and NAND.bin are OpenIPC's boot images. NAND and SD run in
QEMU up to U-Boot's prompt; QEMU has no eMMC here: that runs in Unicorn, with the boot
partition's data handed over by the model.
"""
import argparse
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

import ifliegen_bootcheck as bc  # noqa: E402
from compare import symbols  # noqa: E402
from emu import IMI  # noqa: E402
from sd_qemu import run  # noqa: E402
from sd_image import fat_fs, mbr  # noqa: E402

BLOCK, PAGE, SPARE, CHIP = 0x20000, 0x800, 0x40, 0x8000000
NAND = {'IPL': 1, 'IPL_CUST': 2, 'TF_A': 3, 'UBOOT': 4}
MMC_BUF = 0x22000000
NO_TFA = 'Linux will have no PSCI'
PROMPT = 'OpenIPC # '


def build(out, name, config):
    d = os.path.join(out, name)
    subprocess.run(['make', '--no-print-directory', '-C', os.path.dirname(sys.path[0]), 'SOC=ssc034a',
                    'OUT=' + d, 'CONFIG=' + config], check=True, stdout=subprocess.DEVNULL)
    return open(d + '/ipl.bin', 'rb').read(), symbols(d + '/ipl.elf')


def raw_nand(data):
    data = data.ljust(CHIP, b'\xff')
    return b''.join(data[i:i + PAGE] + b'\xff' * SPARE for i in range(0, CHIP, PAGE))


def damaged(data, *at):
    data = bytearray(data)
    for i in at:
        data[i] ^= 1
    return bytes(data)


def nand_cases(nand, ipl):
    good = bytearray(nand)
    good[BLOCK:2 * BLOCK] = ipl.ljust(BLOCK, b'\xff')
    good[NAND['IPL_CUST'] * BLOCK:NAND['TF_A'] * BLOCK] = b'\xff' * BLOCK
    good = bytes(good)
    tfa, uboot = NAND['TF_A'] * BLOCK, NAND['UBOOT'] * BLOCK
    return [('NAND', good, True, False, ''),
            ('NAND, damaged TF-A', damaged(good, tfa + 0x100), True, True, 'bad TF-A data CRC'),
            ('NAND, no TF-A', good[:tfa] + b'\xff' * BLOCK + good[tfa + BLOCK:], True, True, 'no TF-A image'),
            ('NAND, damaged U-Boot', damaged(good, uboot + 0x100), False, False, '')]


def card(files):
    return bytes(mbr(64 << 20, [(12, 2048, fat_fs(63 << 20, files, 32, 1, None, 2048))]))


def sd_cases(nor, ipl):
    good = ipl.ljust(bc.IPL_ROOM, b'\xff') + nor[bc.IPL_ROOM:]
    empty = ipl.ljust(len(nor), b'\xff')
    ub, tfa = bytes(uimage_at(nor, bc.UBOOT_AT)), bytes(uimage_at(nor, bc.TFA_AT))
    both = card([('UBOOT', ub), ('TF_A', tfa)])
    alone, broken = card([('UBOOT', ub)]), card([('UBOOT', damaged(ub, 0x100)), ('TF_A', tfa)])
    no_uboot = good[:bc.UBOOT_AT] + b'\xff' * (len(good) - bc.UBOOT_AT)
    return [('SD, blank flash', empty, both, True, False, 'Found TF_A,'),
            ('SD without TF-A, blank flash', empty, alone, True, True, 'Found UBOOT,'),
            ('SD without TF-A, TF-A in flash', no_uboot, alone, True, False, 'Found UBOOT,'),
            ('SD, one file, blank flash', empty, card([('IPL', good)]), True, True, 'Found IPL,'),
            ('damaged card, good flash', good, broken, True, False, 'Found UBOOT,'),
            ('no card, good flash', good, None, True, False, ''),
            ('no card, blank flash', empty, None, False, False, '')]


def uimage_at(nor, at):
    return nor[at:at + 64 + struct.unpack_from('>I', nor, at + 12)[0]]


class Card(bc.LBoard):
    """Answers for the host driver: the job that reads the boot partition gets its data."""

    def give(self, sym, data):
        def back(u, *_):
            u.reg_write(UC_ARM_REG_R0, 0)
            u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR))

        def job(u, *_):
            if u.reg_read(UC_ARM_REG_R3) == MMC_BUF:
                u.mem_write(MMC_BUF, data)
            back(u)
        for f, h in (('sd_job', job), ('sd_reset', back)):
            self.u.hook_add(UC_HOOK_CODE, h, begin=sym[f] & ~1, end=sym[f] & ~1)


def emmc(nor, ipl, sym, verbose):
    cust = nor[bc.CUST:bc.CUST + (struct.unpack_from('<I', nor, bc.CUST + 8)[0] & 0xFFFFFF)]
    ub, tfa = bytes(uimage_at(nor, bc.UBOOT_AT)), bytes(uimage_at(nor, bc.TFA_AT))
    bad = 0
    for strap in (0x88, 0x408):
        for name, stages, want, no_tfa in (
                ('eMMC', (cust, ub, tfa), 'U-Boot', False), ('eMMC, no IPL_CUST', (ub, tfa), 'U-Boot', False),
                ('eMMC, no TF-A', (cust, ub), 'U-Boot', True),
                ('eMMC, damaged U-Boot', (cust, damaged(ub, 0x100), tfa), 'halt', False)):
            data = (ipl + b''.join(stages)).ljust(1536 * 512, b'\xff')
            b = Card(ipl, bc.Flash(bytearray(b'\xff' * 0x100000), bc.W25Q128, (0, 0, 0), 0), bond=9, dram_mb=128,
                     strap=strap, delay=sym['delay_ticks'])
            b.give(sym, data)
            b.boot(IMI)
            text = b.uart.decode('latin1')
            ok = b.err == want and (NO_TFA in text) == no_tfa and (b.tfa is not None) == (
                want == 'U-Boot' and not no_tfa) and (not b.tfa or b.tfa[1])
            if want == 'U-Boot' and ok:
                ok = bytes(b.u.mem_read(bc.UBOOT, len(bc.G['uboot']))) == bc.G['uboot']
            bad += not ok
            print('%s, straps %x: %s' % (name, strap, 'ok' if ok else 'FAILED %s %r' % (b.err, text[-300:])))
            if verbose:
                print(text)
    return bad


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    p.add_argument('--nor', required=True)
    p.add_argument('--nand', required=True)
    p.add_argument('--qemu', default='qemu-system-arm')
    p.add_argument('--machine', default='ssc034a')
    p.add_argument('--out', default='build/ifliegen-stores')
    p.add_argument('-k', default='')
    p.add_argument('-v', action='store_true')
    a = p.parse_args()
    nor, nand = (open(x, 'rb').read() for x in (a.nor, a.nand))
    nor = nor.ljust(0x1000000, b'\xff')
    bc.setup(nor, a.out)
    images = {n: build(a.out, n, 'TFA=1 %s=1' % n.upper()) for n in ('nand', 'sd', 'emmc')}
    jobs = [(n, raw_nand(d), None, up, no, say) for n, d, up, no, say in nand_cases(nand, images['nand'][0])]
    jobs += [(n, *x) for n, *x in sd_cases(nor, images['sd'][0])]
    jobs = [j for j in jobs if re.search(a.k, j[0])]

    def one(job):
        name, flash, cd, up, no_tfa, say = job
        with tempfile.NamedTemporaryFile() as f:
            f.write(flash)
            f.flush()
            text = run(a.qemu, ['-M', '%s,flash-file=%s' % (a.machine, f.name)], cd, (0,),
                       re.escape(PROMPT.encode()) + rb'|\[HALT\]', 100, True)
        ok = (PROMPT in text) == up and ('[HALT]' in text) != up and (NO_TFA in text) == no_tfa and say in text
        return ok, text
    bad = 0
    with ThreadPoolExecutor(3) as ex:
        for j, (ok, text) in zip(jobs, ex.map(one, jobs)):
            bad += not ok
            print('%s: %s' % (j[0], 'ok' if ok else 'FAILED ' + repr(text[-500:])), flush=True)
            if a.v:
                print(text)
    if re.search(a.k, 'eMMC'):
        bad += emmc(nor, *images['emmc'], a.v)
    print('%d failed' % bad)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

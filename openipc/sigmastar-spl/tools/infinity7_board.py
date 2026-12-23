#!/usr/bin/env python3
"""infinity7 and pioneer5 from reset to the SMC that starts BL31, off an eMMC boot partition.

infinity7_board.py IPL.bin IPL_CUST.bin [--soc FAMILY] [--build DIR] [--pm51 FIRMWARE]
                  [--driver]

The vendor's two stages and openipl run on the register model of profiles/<family>.py with
an eMMC host behind it. What each hands over is compared: the SMC's arguments, BL31, U-Boot
and the 8051's firmware in memory, and the last value written to every register.
pioneer5 needs CONFIG='BL31=2 PM51=1' to do all that the vendor's stages do.
"""
import argparse
import importlib
import lzma
import os
import random
import struct
import sys
import zlib

from unicorn import UC_HOOK_CODE, UcError
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC,
                               UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
                               UC_ARM_REG_SP)

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare import symbols  # noqa: E402
from emu import DRAM, IMI, UART  # noqa: E402

HOSTS = {'infinity7': 0x1F283400, 'pioneer5': 0x1F282000}
STRAP = 0x1F0071C0
# set, the vendor's pioneer5 IPL does not look for an SD card first
NO_SD_FUSE = 0x1F204644
SMC = bytes.fromhex('700060e1')
CUST = 0x23C00000
BOOT_READ = 0x80000
ENTRY = {'infinity7': 0x24E00000, 'pioneer5': 0x23E00000}
BL31 = {'infinity7': (0x120, 0x70C6, 0x20040000), 'pioneer5': (0x120, 0x7930, 0x20FC0000)}
# post codes and the last BDMA's registers
MOVING = ((0x1F200800, 0x1F200810), (0x1F200400, 0x1F200480))


def uimage(data, load, entry, arch=2, system=17, kind=5, comp=0):
    head = struct.pack('>IIIIIIIBBBB32s', 0x27051956, 0, 0, len(data), load, entry,
                       zlib.crc32(data), system, arch, kind, comp, b'image')
    return head[:4] + struct.pack('>I', zlib.crc32(head)) + head[8:] + data


def pad(b):
    return b + bytes(-(len(b) - 64) % 0x100)


def media(ipl, cust, tail):
    return ipl + bytes(0x100) + (cust + bytes(0x100) if cust else b'') + tail


def board(soc):
    base, HOST = importlib.import_module('profiles.' + soc).Soc, HOSTS[soc]

    class Board(base):
        """driver: addresses of our two boot-partition calls, which the model answers."""

        def __init__(self, image, boot, driver=None, strap=0x408, **kw):
            self.boot, self.driver, self.strap = boot, driver or {}, strap
            self.host, self.pm51, self.reads = {}, None, 0
            super().__init__(image, **kw)
            # slow, and at 1 GiB there are no aliases to keep
            self.u.hook_del(self.h_dram)

        def setup(self):
            super().setup()
            self.poke(STRAP, self.strap)
            self.poke(NO_SD_FUSE, 1)

        def on_read(self, a, size):
            super().on_read(a, size)
            o = a - HOST
            if o == 0:
                self.poke(a, self.host.get('events', 0))
            elif o == 0x34:
                self.poke(a, 0)
            elif o == 0xFC:
                self.poke(a, 1 if self.host.get(o, 0) & 1 else 0xC)

        def on_write(self, a, size, v):
            super().on_write(a, size, v)
            o = a - HOST
            if not 0 <= o < 0x100:
                return
            self.host[o] = v
            if o == 0:
                self.host['events'] = self.host.get('events', 0) & ~v
            elif o == 0x30 and v & 0x40:
                self.host['events'] = 3
                if v & 8:
                    to = DRAM + (self.host[0x0C] | self.host[0x10] << 16)
                    self.u.mem_write(to, self.boot[:BOOT_READ].ljust(BOOT_READ, b'\xff'))
                    self.reads += 1

        def bdma(self):
            r = [self.peek(0x1F200400 + 4 * i) for i in range(0x1C)]
            if r[2] == 0x640:
                self.pm51 = bytes(self.u.mem_read(DRAM + (r[4] | r[5] << 16), r[8] | r[9] << 16))
            else:
                super().bdma()

        def answer(self, u, a, _size, _d):
            r = [u.reg_read(x) for x in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2)]
            if a == self.driver['read']:
                u.mem_write(r[1], bytes(self.boot[r[0]:r[0] + r[2]]).ljust(r[2], b'\xff'))
                self.reads += 1
            u.reg_write(UC_ARM_REG_R0, 0)
            u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR))

        def go(self, entry, sp, stops, dram_ready=CUST):
            u = self.u
            hook = u.hook_add(UC_HOOK_CODE, lambda _u, a, _s, _d: self.step(a), begin=IMI,
                              end=IMI + 0x3FFFF)
            for a in self.driver.values():
                u.hook_add(UC_HOOK_CODE, self.answer, begin=a, end=a)
            for a in stops:
                u.hook_add(UC_HOOK_CODE, lambda *_: self.done('stop'), begin=a, end=a)
            u.hook_add(UC_HOOK_CODE, lambda *_: u.hook_del(hook), begin=dram_ready, end=dram_ready)
            u.reg_write(UC_ARM_REG_CPSR, self.CPSR)
            u.reg_write(UC_ARM_REG_SP, sp)
            try:
                u.emu_start(entry, 0xFFFFFFFE, count=400_000_000)
            except UcError as e:
                self.err = '%s at pc %08x' % (e, u.reg_read(UC_ARM_REG_PC))
            self.err = self.err or 'count, pc %08x' % u.reg_read(UC_ARM_REG_PC)
            self.regs = [u.reg_read(x) for x in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                                                 UC_ARM_REG_R3)]
            self.mode = u.reg_read(UC_ARM_REG_CPSR) & 0x1FF
            return self

        def last(self):
            v = {}
            for k, n, a, x in self.log:
                if k == 'W' and a & ~0x1FF != UART:
                    for i in range(n):
                        v[a + i] = x >> 8 * i & 0xFF
            return v

    return Board


def smcs(image, at):
    return [at + i for i in range(0, len(image) - 3, 4) if image[i:i + 4] == SMC]


def main():
    p = argparse.ArgumentParser()
    p.add_argument('ipl')
    p.add_argument('cust')
    p.add_argument('--soc', default='infinity7')
    p.add_argument('--build')
    p.add_argument('--pm51')
    p.add_argument('--driver', action='store_true', help='our eMMC driver on the modelled host')
    p.add_argument('-v', action='store_true')
    a = p.parse_args()
    build = a.build or 'build/' + a.soc
    ipl, cust = open(a.ipl, 'rb').read(), open(a.cust, 'rb').read()
    ours, sym = open(build + '/ipl.bin', 'rb').read(), symbols(build + '/ipl.elf')
    prof, Board = importlib.import_module('profiles.' + a.soc), board(a.soc)
    r = random.Random(7)
    at, n, load = BL31[a.soc]
    bl31, entry = cust[at:at + n], ENTRY[a.soc]
    uboot = bytes(r.choice(b'openipl boot\0\x01\x02\xe5') for _ in range(0x20000))
    packed = lzma.compress(uboot, check=lzma.CHECK_CRC32)
    code = r.randbytes(0x1230)
    pm51 = open(a.pm51, 'rb').read() if a.pm51 else b'PM51' + struct.pack('<H', len(code)) + bytes(10) + code
    driver = {} if a.driver else {k: sym['soc_bootpart_' + k] for k in ('init', 'read')}
    host = HOSTS[a.soc]
    # the host's own state, all but the phase that our set-up writes
    moving = MOVING + ((host, host + 0x3C), (host + 0x40, host + 0x100))
    bad = 0
    for arch in (2, 22):
        fw = uimage(packed, 0, entry, arch, comp=3) + pm51
        tf = pad(uimage(bl31, load, load, 22, 25, 17))
        v = Board(ipl, media(ipl, cust, fw)).go(IMI, prof.STACK, smcs(cust, CUST))
        o = Board(ours, media(ours, cust, tf + fw), driver).go(IMI, prof.STACK,
                                                              smcs(ours, IMI),
                                                              sym['soc_load'])
        name = 'arm64' if arch == 22 else 'arm'
        if a.v or v.err != 'stop' or o.err != 'stop':
            print('vendor %s\n%s\nours %s\n%s' % (v.err, v.uart.decode('latin1'), o.err,
                                                  o.uart.decode('latin1')))
        if v.err != 'stop' or o.err != 'stop':
            sys.exit(1)
        memory = [(x.u.mem_read(entry, len(uboot)) == uboot,
                   bytes(x.u.mem_read(load, 0x40000)), x.pm51) for x in (v, o)]
        diffs = ['smc arguments: vendor %s, ours %s' % tuple(' '.join('%x' % i for i in x.regs)
                                                             for x in (v, o))] \
            if v.regs != o.regs else []
        if v.mode != o.mode:
            diffs.append('CPU mode: vendor %x, ours %x' % (v.mode, o.mode))
        for what, x, y in zip(('U-Boot', 'BL31', 'PM51'), *memory):
            if x != y or x is False:
                diffs.append('%s differs' % what)
        lv, lo = v.last(), o.last()
        for x in sorted({x & ~3 for x in set(lv) | set(lo)}):
            pv, po = ([s.get(x + i) for i in range(4)] for s in (lv, lo))
            if pv != po and not any(i <= x < j for i, j in moving):
                diffs.append('%04x.%02x: vendor %s, ours %s' % ((x - 0x1F000000) >> 9,
                                                                (x & 0x1FF) >> 2, pv, po))
        print('%s, %s U-Boot: %d registers, SMC %s, %d boot partition reads by us, '
              '%d differences' % (a.soc, name, len({x & ~3 for x in lv}),
                                  ' '.join('%x' % i for i in o.regs), o.reads, len(diffs)))
        for d in diffs:
            print('  ' + d)
        bad += len(diffs)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

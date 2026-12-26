#!/usr/bin/env python3
"""nand_formats.py VENDOR-DIR [-j N] [-k WORD] [--seeds N] [-v]

The older families' and iford's/ifliegen's NAND formats: their IPL_CUST (VENDOR-DIR holds
u-boot's openipc/*.bin) against src/store's NAND code built for the family with a stub around it.
"""
import argparse
import lzma
import os
import random
import struct
import subprocess
import tempfile
from concurrent.futures import ProcessPoolExecutor

from unicorn.arm_const import UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC, UC_ARM_REG_SP

import nand_image as I
from bootcheck import uimage
from emu import UART
from nand_model import FLIPPED, LOST, REPORTED, Nand, NandBoard, Record

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
UBOOT = 0x23E00000
B = I.BLOCK
G = {}

STUB = r'''
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "nand.h"
asm(".section .head,\"ax\"\n.arm\n.globl _start\n_start:\nldr sp,=0xA0024000\nblx stub\n.ltorg\n.text\n.syntax unified\n");
void soc_nor_setup(void) { }
void soc_nor_clock(uint8_t mhz) { w8(0x1F203E00, mhz); }
int auth_wanted(void) { return 0; }
uint32_t signed_len(uint32_t len) { return len; }
void stamp(uint32_t mark, const char *name) { (void)mark; (void)name; }
void post(uint32_t code) { (void)code; }
void mmu_on(uint32_t table) { (void)table; }
void mmu_off(void) { }
const struct store uart_store;
void __attribute__((noreturn, used)) stub(void)
{
	uint32_t entry;
	const char *why = store_load(&nand_store, 0x8000000, &entry);

	print(why ? why : "ok");
	print("\r\n");
	if (why)
		__builtin_trap();
	((void (*)(void))entry)();
	for (;;)
		;
}
'''
SOC_H = '''
#define SOC_FSP 0x%x
#define SOC_QSPI 0x%x
#define L3BRIDGE 0x1022
#define BDMA0 0x1002
#define PM_CLKGEN 0x000E
#define UART0 0x1108
#define SOC_NAND_PARTS %s
#define SOC_NAND_RECORD 0x%xu
#define SOC_NAND_TABLE 0x%xu
#define SOC_NAND_UBOOT %d
#define SOC_NAND_UBOOT2 %d
#define SOC_NAND_HINT %d
'''
SOURCES = ['store/spinand.c', 'store/nand_cis.c', 'store/parts_pni.c', 'store/nand_ecc.c',
           'common/load.c', 'common/uimage.c', 'common/libc.c', 'common/console.c', 'common/bus.c']


class Family:
    def __init__(self, cust, fsp=0x16, record=0xA0010000, table=0xA0010A00, uboot=(22, 25),
                 parts='NAND_PARTS_OLD', base=0x23C00000, sni=None, pni=None, regs=None,
                 hint=0):
        self.hint = hint
        self.cust, self.fsp, self.record, self.table, self.uboot = cust, fsp, record, table, uboot
        self.parts, self.base, self.sni, self.pni, self.regs = parts, base, sni, pni, regs or {}


FAMILIES = {
    'infinity6': Family('infinity6-ipl-cust.bin', uboot=(28, 34), hint=3, sni='infinity6-nand-sni.bin',
                        pni='infinity6-nand-pni.bin'),
    'infinity6b0': Family('infinity6b0-ipl-cust.bin', sni='infinity6b0-nand-sni.bin',
                          pni='infinity6b0-nand-pni.bin'),
    'infinity6e': Family('infinity6e-ipl-cust.bin', fsp=0x100D, sni='infinity6e-nand-sni.bin',
                         pni='infinity6e-nand-pni.bin'),
    'infinity2m': Family('infinity2m-nand-ipl-cust.bin', record=0xA000A000, table=0xA000AA00,
                         uboot=(22, 28), hint=6, sni='infinity2m-nand-sni.bin',
                         pni='infinity2m-nand-pni.bin'),
    'mercury6': Family('mercury6-ipl-cust.bin', sni='infinity6b0-nand-sni.bin',
                       pni='infinity6b0-nand-pni.bin'),
}
NAMED = {
    'iford': Family(None, fsp=0x100D, table=0xA0010E00, parts='NAND_PARTS_SNIF'),
    'ifliegen': Family(None, fsp=0x100D, table=0xA0010E00, parts='NAND_PARTS_SNIF'),
}


def build(name, f, tmp):
    d = os.path.join(tmp, name)
    os.makedirs(d, exist_ok=True)
    with open(d + '/soc.h', 'w') as x:
        x.write(SOC_H % (f.fsp, f.fsp + 1, f.parts, f.record, f.table, *f.uboot, f.hint))
    with open(d + '/stub.c', 'w') as x:
        x.write(STUB)
    src = [d + '/stub.c'] + [HERE + '/src/' + s for s in SOURCES] + \
        [HERE + '/xz/' + s for s in ('xz_crc32.c', 'xz_crc64.c', 'xz_dec_lzma2.c', 'xz_dec_stream.c')]
    cc = os.environ.get('CROSS_COMPILE', 'arm-linux-gnueabihf-')
    subprocess.check_call(
        [cc + 'gcc', '-std=gnu11', '-Os', '-w', '-march=armv7-a', '-mthumb', '-mfloat-abi=soft',
         '-ffreestanding', '-fno-pic', '-fno-stack-protector', '-fno-tree-loop-distribute-patterns',
         '-mno-unaligned-access', '-ffunction-sections', '-fdata-sections', '-DCFG_BOOT_TIMES=0',
         '-DCFG_POST_CODES=0', '-I' + HERE + '/src/include', '-I' + HERE + '/src/store', '-I' + d,
         '-nostdlib', '-static', '-no-pie', '-Wl,--gc-sections,--build-id=none,--no-warn-rwx-segments',
         '-Wl,-T,' + HERE + '/src/cpu/ipl.ld',
         '-Wl,--defsym=TRAILER_ROOM=0,--defsym=IPL_LEAST=0,--defsym=IPL_LIMIT=0xA000,--defsym=VAR_LIMIT=0x20000,--defsym=STACK_TOP=0x24000',
         '-u', 'stub', '-o', d + '/t.elf'] + src)
    subprocess.check_call([cc + 'objcopy', '-O', 'binary', d + '/t.elf', d + '/t.bin'])
    with open(d + '/t.bin', 'rb') as x:
        return x.read()


def image(f, job):
    """Raw flash pages, the chip's record and the partition table, as programmed."""
    rec = bytearray(G['i2m list'][job['chip'] * 512:][:512])
    rec[0x2E:0x32] = bytes(job.get('hint', (0, 0, 0, 0)))
    r = Record(rec)
    table = I.old_table(job['layout'], r.pages, r.page) if job['table'] else b'\xff' * 0x200
    images = {('UBOOT', 0): G['uboot'], ('UBOOT', 1): G['uboot2'], 'UBOOT': 1}
    c = I.numbered(I.Chip(r.page, r.pages, r.blocks, job['bad']), bytes(rec), G['i2m list'], table,
                   images, job['layout'])
    return r, c, bytes(rec), table


def boot(which, job):
    f = FAMILIES[job['family']]
    r, c, rec, table = image(f, job)
    full = G['full'].get(r.ident)
    if full:
        r.run, r.next, r.last = full.run, full.next, full.last
    n = Nand(r, c.data, job['bad'], job.get('faults'))
    vendor = which == 'vendor'
    b = NandBoard(G[job['family'], which], n, soft_cs=False, fsp=0x1F000000 + f.fsp * 0x200,
                  strap=4, base=f.base if vendor else 0xA0000000, regs={0x1F001C7C: 0x4000, **f.regs})
    b.poke(UART + 0x18, 3)
    b.booting = True
    if vendor:
        b.u.mem_write(f.record, rec)
        b.u.mem_write(f.table, table)
        b.u.reg_write(UC_ARM_REG_C1_C0_2, 0xF00000)
        b.u.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
        b.u.reg_write(UC_ARM_REG_SP, 0xA0018000)
    b.boot([UBOOT], entry=f.base if vendor else 0xA0000000, limit=job.get("limit", 15_000_000))
    code = bytes(b.u.mem_read(UBOOT, len(G['code'])))
    copy = {G['code']: 0, G['code2']: 1}.get(code) if b.err == hex(UBOOT) else None
    end = 'halt' if b.err != hex(UBOOT) else 'U-Boot' if copy is not None else 'garbage'
    spans = [(at * r.pages, (at + nb + sp) * r.pages) for name, at, nb, sp in job['layout']
             if name == 'UBOOT']
    first, last = spans[copy or 0] if spans else (0, 0)
    pages = []
    for e in n.log:
        if e[0] == 'read' and e[2] < r.page and first <= e[1] < last and e[1] not in pages and \
                e[1] // r.pages not in job['bad']:
            pages.append(e[1])
    marked = [e for e in n.log if e[0] == 'read' and e[2] < r.page and e[3] > 4 and
              e[1] // r.pages in job['bad'] and any(a <= e[1] < z for a, z in spans)]
    return dict(end=end, copy=copy, pages=pages, marked=marked, wrong=n.faulty, uart=b.uart.decode('latin1'),
                writes=[e for e in n.log if e[0] in ('erase', 'program')], err=b.err, regs=n.die_regs,
                log=n.log)


def jobs(seeds):
    out = []

    def add(name, layout, chip=2, bad=(), table=True, **kw):
        out.append(dict(name=family + ', ' + name, family=family, chip=chip, layout=layout,
                        bad=set(bad), table=table, **kw))
    kinds = {v: k for k, v in I.OLD_TYPES.items()}
    chips = len(G['i2m list']) // 512
    for family, f in FAMILIES.items():
        raw = G[f.pni]
        n = struct.unpack_from('<H', raw, 12)[0]
        lay = [struct.unpack_from('<4H', raw, 16 + 8 * i) for i in range(n)]
        lay = [(kinds[t], at, nb, sp) for at, nb, t, sp in lay if t in kinds]
        first, second = [p[1] for p in lay if p[0] == 'UBOOT']
        blocks, spares = [p[2:] for p in lay if p[0] == 'UBOOT'][0]
        ours = [('CIS', 0, 1, 0), ('IPL', 1, 1, 0), ('IPL_CUST', 2, 1, 0), ('UBOOT', 3, 3, 0),
                ('ENV', 6, 2, 0)]
        add('stock table', lay)
        add("OpenIPC's table", ours)
        for i in range(1, chips):
            add('chip %d' % i, lay, i)
        for b in range(first, first + 3):
            add('block +%d bad' % (b - first), lay, bad=[b])
        add('blocks +0 and +1 bad', lay, bad=[first, first + 1])
        add('all of the first copy bad', lay, bad=range(first, first + blocks + spares))
        for page in (0, 1, 70):
            add('page +%d flipped' % page, lay, faults={first * 64 + page: FLIPPED})
            add('page +%d lost' % page, lay, faults={first * 64 + page: LOST})
            add('page +%d reported lost' % page, lay, faults={first * 64 + page: REPORTED}, alone=True)
        u, u2 = f.uboot
        add('no table', [('UBOOT', u, 3, 0), ('UBOOT', u2, 3, 0)], table=False)
        add('no table, first bad', [('UBOOT', u, 1, 0), ('UBOOT', u2, 3, 0)], table=False, bad=[u])
        if f.hint:
            add('block in the record', [('UBOOT', 9, f.hint, 0), ('UBOOT', 9 + f.hint, 3, 0)],
                hint=(9, 3, 6, 0))
            add('block in the record, table there', lay[:4] + [('UBOOT', 9, f.hint, 0)],
                hint=(9, 3, 6, 0))
        if f.hint == 3:
            add('found later', [('UBOOT', u + 4, 3, 0)], table=False)
        for seed in range(seeds):
            r = random.Random(seed)
            add('seed %d' % seed, lay, r.choice([2, 7, 10]),
                r.sample(range(first, first + 2 * (blocks + spares)), r.randint(1, 4)))
    return out


def expect(job):
    """The first whole copy of U-Boot and its pages, from the layout alone."""
    r = image(FAMILIES[job['family']], job)[0]
    copies = [p for p in job['layout'] if p[0] == 'UBOOT']
    for copy, (_, at, blocks, spares) in enumerate(copies):
        need = -(-len(G['uboot2' if copy else 'uboot']) // r.page)
        pages = [b * r.pages + i for b in range(at, at + blocks + spares) if b not in job['bad']
                 for i in range(r.pages)][:need]
        if len(pages) == need and not any(job.get('faults', {}).get(x) in (LOST, REPORTED) for x in pages):
            return copy, pages
    return None, []


def check(job):
    o = boot('ours', job)
    v = o if job.get('alone') else boot('vendor', job)
    bad = []
    copy, pages = expect(job)
    if o['copy'] != copy:
        bad.append('ours is copy %s, the first whole one is %s' % (o['copy'], copy))
    elif copy is not None and o['pages'] != pages:
        bad.append('ours read %s, the image is in %s' % (o['pages'][:12], pages[:12]))
    if o['marked']:
        bad.append('ours read data of a block marked bad: page %d' % o['marked'][0][1])
    if bad:
        return job['name'], bad, v['uart'] + '\n----\n' + o['uart']
    if v['end'] == 'halt' and o['end'] == 'U-Boot':
        return job['name'], bad, None
    if (v['end'], v['copy']) != (o['end'], o['copy']):
        bad.append('vendor %s %s, ours %s %s' % (v['end'], v['copy'], o['end'], o['copy']))
    elif v['end'] == 'U-Boot' and v['pages'] != o['pages']:
        bad.append('pages differ: %s %s' % (v['pages'][:12], o['pages'][:12]))
    if o['wrong']:
        bad.append('against the chip: %s' % o['wrong'][0])
    if o['writes']:
        bad.append('writes the flash')
    return job['name'], bad, v['uart'] + '\n----\n' + o['uart']


def setup(vendor, tmp):
    def rd(name):
        with open(os.path.join(vendor, name), 'rb') as x:
            return x.read()
    G['i2m list'] = rd('infinity2m-nand-sni-list.bin')
    full = rd('infinity6c-nand-sni-list.bin')
    full = [Record(full[i:i + 512]) for i in range(0, len(full), 512)]
    G['full'] = {x.ident: x for x in full if x.good}
    for i, k in enumerate(('', '2')):
        G['code' + k] = random.Random(i).randbytes(200000)
        G['uboot' + k] = uimage(lzma.compress(G['code' + k], check=lzma.CHECK_CRC32), 3, 0, UBOOT)
    for name, f in FAMILIES.items():
        G[name, 'vendor'] = rd(f.cust)
        for x in (f.sni, f.pni):
            G[x] = rd(x)
        with open(os.path.join(tmp, name, 't.bin'), 'rb') as x:
            G[name, 'ours'] = x.read()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('vendor')
    ap.add_argument('-j', type=int, default=4)
    ap.add_argument('-k', default='')
    ap.add_argument('--seeds', type=int, default=20)
    ap.add_argument('-v', action='store_true')
    a = ap.parse_args()
    failed, more = 0, []
    with tempfile.TemporaryDirectory() as tmp:
        for name, f in FAMILIES.items():
            build(name, f, tmp)
        setup(a.vendor, tmp)
        todo = [j for j in jobs(a.seeds) if a.k in j['name']]
        with ProcessPoolExecutor(a.j, initializer=setup, initargs=(a.vendor, tmp)) as ex:
            for name, bad, uart in ex.map(check, todo, chunksize=2):
                failed += bool(bad)
                if uart is None:
                    more.append(name)
                for x in bad:
                    print('%s: %s' % (name, x))
                if a.v and bad:
                    print(uart)
    print('%d checks, %d failed' % (len(todo), failed))
    if more:
        print('ours boots where the vendor does not: ' + '; '.join(more))
    return failed != 0


if __name__ == '__main__':
    raise SystemExit(main())

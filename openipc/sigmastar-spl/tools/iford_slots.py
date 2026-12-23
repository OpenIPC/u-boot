#!/usr/bin/env python3
"""ifliegen_slots.py for iford: the same arguments and environments, NOR.bin is one for ssc029b."""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ifliegen_slots as s  # noqa: E402
import iford_bootcheck as bc  # noqa: E402

NRI, PNI, CUST = bc.NRI, bc.PNI, 0x18000
MOVED = 0x1000


def for_vendor(nor):
    """The A/B build is longer than 0xE000: it looks for the tables behind itself."""
    ipl = s.bc.G['vendor'][0]
    return ipl.ljust(NRI + MOVED, b'\xff') + nor[NRI:CUST - MOVED] + nor[CUST:]


def run(which, nor, kw):
    return boot(which, nor, dict(kw, bond=0x00))


def setup(nor, vendor, ipl):
    nor = nor.ljust(0x100000, b'\xff')
    bc.setup(nor, '')
    bc.G['vendor'] = open(os.path.join(vendor, 'ipl-7addff10.bin'), 'rb').read(), None
    bc.G['ours'] = open(ipl + '.bin', 'rb').read(), bc.symbols(ipl + '.elf')
    bc.G['nor'] = nor


bc.parts, bc.named, bc.CUST = bc.f.parts, bc.f.named, CUST
boot, bc.run = bc.run, run
s.bc, s.setup, s.for_vendor = bc, setup, for_vendor
make = s.subprocess.run
s.subprocess.run = lambda cmd, **kw: make([x.replace('SOC=ssc034a', 'SOC=ssc029b') for x in cmd], **kw)

COPIES = {b'IPL_CUST': (0x160000, 0x100000, 0x8000), b'UBOOT': (bc.UBOOT_AT, 0x120000, bc.UBOOT_ROOM)}


def two_copies(recs):
    out = []
    for x in recs:
        n = bytes(x[:16]).rstrip(b'\0')
        out.append(x)
        if n in COPIES:
            first, second, size = COPIES[n]
            y = bytearray(x)
            x[16:18], y[16:19] = b'\0\1', b'\1\0\0'
            struct.pack_into('<II', x, 20, first, size)
            struct.pack_into('<II', y, 20, second, size)
            out.append(y)
    return out


def loaded(nor, vendor, ipl):
    """Where both take U-Boot from, for each slot."""
    setup(nor, vendor, ipl)
    cust = open(os.path.join(vendor, 'cust-f58d7bd0.bin'), 'rb').read()
    bad = 0
    for slot, meta in enumerate(('0xff,0x7e,0x7d', '0x7e,0xff,0x7d', '0x7e,0x7d,0xff')):
        env = [s.env(n, s.slots(3, meta, slot)) for n in (1, 0)]
        n = bc.parts(s.flash(bc.G['nor'], env).ljust(0x1000000, b'\xff'), two_copies)
        for name, data in ((b'IPL_CUST', cust), (b'UBOOT', nor[bc.UBOOT_AT:bc.UBOOT_AT + bc.UBOOT_ROOM])):
            for at in COPIES[name][:2]:
                n[at:at + len(data)] = data
        v, o = bc.run('vendor', for_vendor(bytes(n)), {}), bc.run('ours', bytes(n), {})
        took = [[at for at in COPIES[b'UBOOT'][:2] if any(x[0] == b'DMA' and x[2] == at for x in r.nor.log)]
                for r in (v, o)]
        ok = v.err == o.err == 'U-Boot' and took[0] == took[1] == [COPIES[b'UBOOT'][slot > 0]]
        bad += not ok
        print('slot %u: %s, U-Boot from %s' % (slot, 'ok' if ok else 'DIFFERS ' + v.err + ' ' + o.err, took))
    return bad


if __name__ == '__main__':
    try:
        s.main()
    except SystemExit as e:
        out = sys.argv[sys.argv.index('--out') + 1] if '--out' in sys.argv else 'build/ifliegen-slots'
        failed = loaded(open(sys.argv[1], 'rb').read()[:0x50000], sys.argv[2], out + '/ipl')
        sys.exit(bool(e.code) or bool(failed))

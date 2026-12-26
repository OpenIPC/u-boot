#!/usr/bin/env python3
"""ifliegen_slots.py NOR.bin VENDOR-DIR [--out DIR] [-k REGEX] [-v]: the A/B slots in the environment.

Boots the vendor's A/B build and openipl with AB_SLOTS=1 from the same flash and compares both
copies of the environment afterwards, for listed and random slot variables.
"""
import argparse
import os
import random
import re
import struct
import subprocess
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ifliegen_bootcheck as bc  # noqa: E402
from compare import symbols  # noqa: E402

IPL = 'ipl-90bf875a.bin'
AT = 0x60000, 0x61000
SIZE = 0x1000
OPTIONS = 'AB_SLOTS=1 FLASH_TABLE=1 FLASH_TABLE_UPDATE=1 PARTS=1 INFLATE=1'
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def env(serial, items, good=True):
    d = b''.join(b'%s=%s\0' % (k.encode(), v.encode()) for k, v in items).ljust(SIZE - 5, b'\0')
    return struct.pack('<IB', zlib.crc32(d) ^ (not good), serial) + d


def values(copy):
    """[valid, serial, {name: value}] of one copy."""
    d = copy[5:]
    items = d[:d.find(b'\0\0')].split(b'\0') if d[0] not in (0, 0xFF) else []
    return [zlib.crc32(d) == struct.unpack_from('<I', copy)[0], copy[4],
            dict(x.decode('latin1').split('=', 1) for x in items if b'=' in x)]


def flash(nor, copies, names=(b'ENV', b'ENV1')):
    def change(recs):
        old = bc.named(recs, b'ENV')
        out = [r for r in recs if r is not old]
        for n, at in zip(names, AT):
            r = bytearray(old)
            r[:16] = n.ljust(16, b'\0')
            struct.pack_into('<II', r, 20, at, SIZE)
            out.append(r)
        return out
    n = bc.parts(nor, change)
    for at, c in zip(AT, copies):
        n[at:at + SIZE] = c
    return bytes(n)


def setup(nor, vendor, ipl):
    bc.setup(nor, '')
    bc.G['vendor'] = open(os.path.join(vendor, IPL), 'rb').read(), None
    bc.G['ours'] = open(ipl + '.bin', 'rb').read(), symbols(ipl + '.elf')
    bc.G['nor'] = nor


def for_vendor(nor):
    """The A/B build is longer than 0xC000 and looks for the tables behind itself."""
    ipl = bc.G['vendor'][0]
    at = -(-len(ipl) // 0x1000) * 0x1000
    return ipl.ljust(at, b'\xff') + nor[bc.NRI:bc.NRI + bc.CUST - at] + nor[bc.CUST:]


def slots(number, meta, select=None, more=()):
    out = [('bootcmd', 'run a'), ('slot_number', str(number)), ('slot_metadata', meta)]
    if select is not None:
        out.append(('slot_select', str(select)))
    return out + [('ethaddr', '00:11:22:33:44:55'), *more]


def jobs(count):
    two = slots(2, '0x7f,0x7e', 0)
    big = [('x%d' % i, 'y' * 200) for i in range(18)]
    out = [
        ('first start', env(1, two), env(0, two)),
        ('second copy newer', env(4, slots(2, '0x7f,0x7e', 0)), env(5, slots(2, '0x6f,0x7e', 0))),
        ('serial wraps', env(0xFF, slots(2, '0x7f,0x7e', 0)), env(0, slots(2, '0x5f,0x7e', 0))),
        ('serial wraps back', env(0, slots(2, '0x7f,0x7e', 0)), env(0xFF, slots(2, '0x5f,0x7e', 0))),
        ('serial far apart', env(200, slots(2, '0x7f,0x7e', 0)), env(3, slots(2, '0x5f,0x7e', 0))),
        ('equal serials', env(7, two), env(7, slots(2, '0x5f,0x7e', 0))),
        ('first copy damaged', env(9, two, False), env(3, slots(2, '0x5f,0x7e', 0))),
        ('second copy damaged', env(3, two), env(9, slots(2, '0x5f,0x7e', 0), False)),
        ('successful', env(1, slots(2, '0xff,0x7e', 0)), env(0, two)),
        ('successful, other selected', env(1, slots(2, '0xff,0x7e', 1)), env(0, two)),
        ('last try', env(1, slots(2, '0x1f,0x7e', 0)), env(0, two)),
        ('no tries left', env(1, slots(2, '0x0f,0x7e', 0)), env(0, two)),
        ('successful wins a tie', env(1, slots(2, '0x7e,0xfe', 0)), env(0, two)),
        ('no select', env(1, slots(2, '0xff,0x7e')), env(0, two)),
        ('no slot variables', env(1, [('bootcmd', 'run a')]), env(0, two)),
        ('wrong number', env(1, slots(3, '0x7f,0x7e', 0)), env(0, two)),
        ('one slot', env(1, slots(1, '0x3f', 0)), env(0, two)),
        ('three slots', env(1, slots(3, '0x21,0x35,0x33', 0)), env(0, two)),
        ('large environment', env(1, slots(2, '0x7f,0x7e', 0, big)), env(0, two)),
    ]
    r = random.Random(5)
    for i in range(count):
        n = r.randint(1, 3)
        meta = [r.getrandbits(8) for _ in range(n)]
        if not any(x & 0xF0 for x in meta):
            meta[0] |= 0x30
        text = ','.join('0x%x' % x for x in meta) + r.choice(['', ','])
        s = r.getrandbits(8)
        out.append(('random %d' % i, env(s, slots(n, text, r.randrange(n))),
                    env(s + r.choice([-1, 1]) & 0xFF, slots(2, '0x4f,0x5f', 1))))
    return out


def check(job):
    name, a, b = job
    nor = flash(bc.G['nor'], (a, b)).ljust(0x1000000, b'\xff')
    v, o = bc.run('vendor', for_vendor(nor), {}), bc.run('ours', nor, {})
    sides = [[bytes(x.nor.data[at:at + SIZE]) for at in AT] for x in (v, o)]
    ok = v.err == o.err == 'U-Boot' and sides[0] == sides[1]
    text = ' | '.join('%s %d %s' % (g, s, ' '.join(x.get(k, '-') for k in ('slot_select', 'slot_metadata')))
                      for g, s, x in map(values, sides[1]))
    if not ok:
        text += '\n  vendor: %s %s\n%s\n--\n%s' % (
            v.err, [(values(c)[:2], {k: q for k, q in values(c)[2].items() if 'slot' in k})
                    for c in sides[0]], v.uart.decode('latin1')[-900:], o.uart.decode('latin1')[-500:])
    return name, ok, sides[0] != [a, b], text


OWN = (('no valid environment', env(1, slots(2, '0x7f,0x7e', 0), False), b'\xff' * SIZE, None),
       ('no slot can start', env(1, slots(2, '0x0f,0x0e', 0)), env(0, []), None),
       ('no second partition', env(1, slots(2, '0x7f,0x7e', 0)), env(0, []), (b'ENV',)),
       ('four slots', env(1, slots(4, '0x31,0x32,0x33,0x35', 0)), env(0, []), 'select=3 0x31,0x32,0x33,0x25'))


def own(job):
    """Where the vendor halts or damages the environment: ours starts U-Boot."""
    name, a, b, what = job
    names = what if isinstance(what, tuple) else (b'ENV', b'ENV1')
    o = bc.run('ours', flash(bc.G['nor'], (a, b), names).ljust(0x1000000, b'\xff'), {})
    after = [bytes(o.nor.data[at:at + SIZE]) for at in AT]
    if isinstance(what, str):
        x = values(after[1])[2]
        good = values(after[1])[0] and 'select=%s %s' % (x['slot_select'], x['slot_metadata']) == what
    else:
        good = after == [a, b]
    return name, o.err == 'U-Boot' and good, False, o.uart.decode('latin1')[-300:] if not good else o.err


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    p.add_argument('nor')
    p.add_argument('vendor')
    p.add_argument('--out', default='build/ifliegen-slots')
    p.add_argument('--random', type=int, default=20)
    p.add_argument('-k', default='')
    p.add_argument('-v', action='store_true')
    a = p.parse_args()
    subprocess.run(['make', '--no-print-directory', '-C', ROOT, 'SOC=ssc034a', 'OUT=' + os.path.abspath(a.out),
                    'CONFIG=TFA=1 ' + OPTIONS], check=True, stdout=subprocess.DEVNULL)
    args = open(a.nor, 'rb').read()[:0x50000], a.vendor, a.out + '/ipl'
    n = bad = wrote = 0
    with ProcessPoolExecutor(4, initializer=setup, initargs=args) as ex:
        for f, todo in ((check, jobs(a.random)), (own, OWN)):
            for name, ok, w, text in ex.map(f, [j for j in todo if re.search(a.k, j[0])]):
                n, bad, wrote = n + 1, bad + (not ok), wrote + w
                if a.v or not ok:
                    print('%s: %s, %s' % (name, 'ok' if ok else 'DIFFERS', text))
    print('%d environments, %d rewritten by the vendor, %d differ' % (n, wrote, bad))
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""header_check.py [VENDOR] [FAMILY=IPL.bin...]

The header form mkipl.py asks for, against every vendor IPL in VENDOR (<family>/ipl-<md5>.bin),
and against our images.
"""
import glob
import struct
import sys

import mkipl

# damaged or odd dumps, see the collection's README
ODD = {'infinity3': 3, 'mercury6': 3}


def main():
    ours = [x for x in sys.argv[1:] if '=' in x]
    root, bad = next((x for x in sys.argv[1:] if '=' not in x), None), 0
    for family, form in mkipl.FORMS.items() if root else ():
        files = sorted(glob.glob('%s/%s/ipl-*.bin' % (root, family)))
        codes, odd = set(), 0
        for f in files:
            data = open(f, 'rb').read()
            size = struct.unpack_from('<H', data, 8)[0]
            why, big = mkipl.check(data[:size], family)
            odd += bool(why)
            bad += big
            if not why:
                codes.add(8 + 4 * data[0])
            if form[2] and why:
                print('%s: %s' % (f, ', '.join(why)))
        bad += odd > ODD.get(family, 0) or not files
        print('%s: %u vendor IPLs, %u odd, code at %s' % (
            family, len(files), odd, ' '.join('0x%x' % x for x in sorted(codes))))
    for x in ours:
        family, f = x.split('=', 1)
        why, _ = mkipl.check(open(f, 'rb').read(), family)
        bad += bool(why)
        print('%s: %s' % (f, ', '.join(why) or 'ok'))
    print('%u families, %u of our images, %u failed' % (len(mkipl.FORMS) if root else 0, len(ours), bad))
    sys.exit(bad > 0)


if __name__ == '__main__':
    main()

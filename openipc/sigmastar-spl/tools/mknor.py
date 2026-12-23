#!/usr/bin/env python3
"""mknor.py IPL.bin IN.bin OUT.bin [--keep-cust]: put openipl in a NOR image, IPL_CUST erased."""
import sys

ipl, img = open(sys.argv[1], 'rb').read(), bytearray(open(sys.argv[2], 'rb').read())
if len(ipl) > 0x9000:
    sys.exit('the IPL has 0x9000 bytes before the flash table')
img[:0x9000] = ipl + b'\xff' * (0x9000 - len(ipl))
if '--keep-cust' not in sys.argv:
    img[0x10000:0x20000] = b'\xff' * 0x10000
open(sys.argv[3], 'wb').write(img)

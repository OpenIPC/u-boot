#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0+
"""Set the bundled Hi3519DV500 BL31 counter and delay divisor to 24 MHz."""

import argparse
import hashlib
from pathlib import Path
import struct

ORIGINAL = '920fbc52a370fc9a1dfc65083c35bdbd35877c611989149f1d42c68a9942340c'
PATCHED = '3fdc32c540b3de871687bbd2671fc5ae0770eb5795c59674778f545286583ab6'


def patch(blob):
    # Offsets are specific to the V2.0.1.1 image documented in bl31.README.
    digest = hashlib.sha256(blob).hexdigest()
    if digest != ORIGINAL:
        raise ValueError(f'expected original 25 MHz BL31, got SHA-256 {digest}')

    data = bytearray(blob)
    # plat_get_syscnt_freq2: mov w0, #0x3600; movk w0, #0x16e, lsl #16
    struct.pack_into('<II', data, 0x2d98, 0x5286c000, 0x72a02dc0)
    # plat_timer_ops.clk_div (ticks per microsecond)
    struct.pack_into('<I', data, 0x57dc, 24)
    if hashlib.sha256(data).hexdigest() != PATCHED:
        raise ValueError('unexpected patched BL31 digest')
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='original bl31.bin')
    parser.add_argument('output', type=Path, help='new file, must not exist')
    args = parser.parse_args()
    try:
        data = patch(args.source.read_bytes())
        with args.output.open('xb') as out:
            out.write(data)
    except (OSError, ValueError) as error:
        parser.exit(1, f'{parser.prog}: {error}\n')


if __name__ == '__main__':
    main()

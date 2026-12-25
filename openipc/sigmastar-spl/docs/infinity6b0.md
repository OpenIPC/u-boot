# infinity6b0: SSC333, SSC335(DE), SSC337(DE)

On silicon: SSC335DE, package 0a, DDR3 1866, 128 MiB, from an SD card to U-Boot's prompt. Nothing else. bank.index = 0x1F000000 + bank*0x200 + index*4.
Images: IPL b05=g05c44be (OpenIPC ships it) b24=g24c6467 b40=g40bd5ed b8e=g8e218b4 b5f=g5f1da5a;
IPL_CUST 849d6fd6 (g05c44be) b083609a (g24c6467) b1184f79 (g40bd5ed) 91c68679 (g8e218b4)
43cc3eb7 (g5f1da5a) b428a803 (ga5fc26a).

**cust-b428a803.bin (ga5fc26a) is damaged**: header sum 265bd309, body sums to 0e012155; the vendor IPL
says "Checksum NG" too. Cut from a dump at the odd offset 0x45d8. Only its strings were read. All other images
of both families have a right checksum.

## Functions of the IPL (addresses of g05c44be) and their status
| vendor | what | status |
|---|---|---|
| a000010c, a00001e8, a0000484..a000068c | RSA-2048 and SHA-256 engine, signature check (bank 1122) | option AUTH: shared auth.c, same writes |
| a0000334 | FSP transfer start and poll | shared spinand.c |
| a000034a, a0000704, a0001220, a000120c | memcpy, sums, header check | libc.c, uimage.c, cust.c |
| a0000380 | core voltage by lines (000e, 000f, 0014, 101e) | done: soc_voltage |
| a0000750 | NAND page data by BDMA | shared spinand.c |
| a00007f4..a00009cc, a0000fb0, a0001004 | FSP bytes, status, ID, reset, page read, bad block | shared spinand.c |
| a0000a84..a0000b36, a0000e28 | console | console.c |
| a0000b48, a0000b58 | empty table-update stubs | not ported: do nothing |
| a0000b68 | find a partition's block, read with bad blocks and backup | shared parts_pni.c |
| a0000eac, a0000ec4 | timer read, delay | cpu.c, bus.c |
| a0000f00, a0000f18 | boot time stamps | option BOOT_TIMES |
| a0000f68, a0000f94 | halt, MIU flush (1022) | boot.c, bus.c |
| a0001230 | everything else, below | |
| a0003a9c, a0003c08.. | clean and disable caches, memcpy/memset | cpu.c, libc.c |

In a0001230, in order: straps and package (soc.c), pads, UART (soc.c), reset cause and watchdog message
(RESET_CAUSE), suspend mark 000e.12 = BABE (RESUME), analog 1033/0031, DDR + MIU PLL (ddr.c), DDR fuse trims, USB stop,
arbiter table, CPU PLL and clock switch, flash clock, fuse trims of audio/EMAC/UTMI (soc_analog_trim), stop fuse
(DISABLED_HALT), DRAM open, size, BIST, package to 1004.10, boot source, NOR (nor.c, parts_mxp.c), NAND, IPL_CUST check
(cust.c), jump.

IPL_CUST: the same drivers again plus xz (23c01650), LZ "MZ" (23c023d0, 23c027a8), U-Boot loading (23c03260).
Its only lasting effect on hardware is the read mode, BDMA and 1004.00/02 mailbox: shown by running each vendor pair
whole in QEMU against our IPL alone (see Checks). MZ decompression: not ported, OpenIPC's U-Boot is xz and no field
image here has an MZ U-Boot.
USB strap (000e.1f bit 14 clear): the ROM has loaded the next stage already and the IPL jumps to it. Not ported:
without the host tool there is nothing to jump to; ours says so and waits on the UART.

## Differences between builds
- Same DRAM values for every package a build knows, but g5f1da5a (oldest) has another tuning of 0x15: ana 1d=0,
  29=66, 2c..2f=0303/3333, 0d=8333, 6c=55, 1012.00=1F. Ours has the newer one.
- 0x0D only in g24c6467. It also puts all packages but 0x1F's in the PM pad group; g05c44be only 0A 0B 0E 0F.
- g24c6467 and g40bd5ed close gate 1038.17[4] before switching. Ours does.
- g5f1da5a: 1012.20/40 = 801d, no 2a/4a, no UTMI current trim 1421.16/17.
- 1004.10: mask 1B in g05c44be and g5f1da5a, 3 in the rest; flag 0x200 (fuse 0020.05[2:1]) only in g05c44be, g24c6467,
  g5f1da5a. Ours: 1B with the flag, what OpenIPC's U-Boot sees today.
- g8e218b4 is a customer build: voltage level 3, console and 103c.15/101e.0c/07/51 pads of one board. Not taken.
- Signing: g05c44be, g8e218b4, g5f1da5a use an RSA key in the fuses. g24c6467, g40bd5ed take the key from the image
  (sizes at +0x10, +0x12; key before the image's end) and compare its SHA-256 with fuses 0020.16..1d and
  indirect 0020.29=2040+n -> 2E/2F, last byte first, unlocked by 0020.03[8]; fuse 0020.04[7] skips digest bytes 4..7.
  Option AUTH_KEY_HASH=1.

## Deliberate differences of ours
- DDR fuse trims stop at 31; the vendor's 5-bit sum wraps to 0 (60 of 240 cases tried).
- 1421.16: the vendor clears bit 12 and sets bit 15; ours clears both first.
- Packages without DRAM settings halt with a message; the vendor goes on with none.
- Fuse 0020.05[4:3] = 1 or 2 stops the vendor (0x1F004014 = 0809 has it); ours only with DISABLED_HALT=1.
- Watchdog flag is not cleared when read, so U-Boot and Linux can still see it.
- No partition table on NOR: U-Boot at 0x20000 (the vendor's IPL halts here).
- NAND path of the vendor writes 10, 50 to 000e.00 where 000e.20+1 was meant. Not copied.

## IMI is 96 KiB (0xA0000000..0xA0017FFF)
Image < 0x9000, variables < 0xF000, times 0xF000, stack from 0x18000 down, NAND record 0x10000, table 0x10A00.
Shared parts_cis.c uses 0xA0018000: outside, must not be used on these dies (not linked here).

## SPI NAND, as the vendor does it
- FSP 0016 (60 tx, 65 rx, 6a/6b sizes, 6c=7, 6d fire, 6e done, 6f clear, 75/76), QSPI 0017, hardware chip select.
  Set-up: 1004.02=20, 101e.50=0, 0017.7a=0, 000e.35=8, 0017.7d=3800, .70=17, reset FF, wait.
- Data by BDMA: 0017.7d=1800, .70=17, .72=1; 1002.02=4035, .03=2000 into IMI else 0, source = column (|1000 for
  odd blocks if record +1a). ECC bits C0[5:4]: 2 = lost.
- Blocks of the chip record come from the ROM in 1004.08,0a,0c,0e,10 (low byte, high must be 0). The shared store
  tries even blocks 0..8 instead: more, not less.
- Page 0 -> 0xA0010000 "MSTARSEMIUSFDCIS", record at +10: id length, id.., +10 spare, +12 page, +14 pages, +1a planes,
  +1d MHz. Page 1 -> 0xA0010A00: byte sum of 4..1FF, count at +c, entries {block, blocks, type, spares} of 8 bytes.
  Types: 3 IPL, 1 IPL_CUST, 6 U-Boot, d env, 20 CIS. No table: 1 -> 10 (2 spares, backup 13), 6 -> 16 (1, 19), 10 -> 2a (6, 3a).
- Another chip than the record's: a list in pages 2.. (0x200 each); on a match the vendor **erases and rewrites the
  record's block**. Shared: only with NAND_TABLE_UPDATE.
- Bad block: first spare word of the first page != FFFFFFFF, or ECC lost -> next block within the spares, then the next
  entry's start as backup. With no spares (OpenIPC's table) the vendor's chain dies on a bad block in U-Boot.
- Clock by MHz: < 56 or other 54M; 56..6b 86M (1038.6d &= ~20, 1038.32=4|10, 000e.21=18|40, 000f.01 |= 1000);
  >= 6c 108M (1038.32=0|10, 000e.21=1c|40, 000f.01 |= 1000).
- g24c6467 without a good header loads 0x200000 bytes blindly.

## Checks
- tools/infinity6_builds.py: ordered writes and delays, up to 20 seeds per package, 5 builds: 0 mismatches, with the
  rules in tools/profiles/infinity6b0.py for the differences above (g5f1da5a without 0x15).
- Resume 18 runs, stop fuse, trims at the limits. Mutations: 10 of 10 caught (strap mask only by g05c44be, g5f1da5a:
  the rule for the others hides it), 2 controls clean.
- tools/infinity6_boot.py: 5 machines, 8 packages, state at U-Boot's first instruction, prompt; --nand the same.
- Whole vendor pairs in QEMU: only the differences listed above remain.
- tools/infinity6_crypt.py: engine writes and key hash.

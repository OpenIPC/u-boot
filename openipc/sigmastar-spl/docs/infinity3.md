# infinity3: MSC313E, MSC316DC, MSC316DM (also DE, QE), MSC318

Nothing here was tested on silicon.
Code: src/soc/infinity3. Checks: tools/infinity3_check.py (register traces, all vendor builds),
tools/infinity3_handoff.py (QEMU, state at U-Boot's entry),
forced.py (DDR types no fuse gives), authcmp.py (crypto engine writes), serial.py, prompt.py.

## Chip
- One Cortex-A7, SVC mode, no GICv3. The ROM loads the IPL from flash 0x4000 to 0xA0000000 (64 KiB of IMI in all, sp A000D000).
- Header: 0x04 "IPL_", 0x08 u16 size, 0x0C u32 sum of the 32-bit words from 0x10 to size. Size need not be a multiple of 16.
  g0c706bb has a 12-byte header without a sum, its code starts at 0x0C. IPL_CUST is the same with "IPLC", size 0 = 0xF000.
- Boot source: 0038.70 & 0x3C: 04 SPI NAND, 08 eMMC, 10 parallel NAND, 20 NOR. Bit 0: check signatures.
- DDR type from the fuses, 0020.05: a = [11:10], b = [7:5]
  | a | b = 0 | 1 | 2 | 4 | 5 | other |
  |---|---|---|---|---|---|---|
  | 0 | 02 always; gfe85e62: 01 always | | | | | |
  | 1 | 00 | 01 | 06 | 02 | 04 | none |
  | 2 | none | 08 | 07 | 03 | 05 | none |
  | 3 | 32 always | | | | | |
- Types: 00 DDR2-1333 256 Mbit; 01, 08 DDR2-1333; 02 03 06 07 DDR3-1866; 04, 05 = 02, 03 with spread clock in
  gd156225, else the same as 02, 03; 30 external DDR3-1600, 32 external DDR3-1866. 30 is not in the fuse map.
- QFN64 images have the type fixed to 01, the 512M1866 image to 32.
- Wrong type for an msc313e with blank fuses: only gfe85e62 assumes DDR2 there. Hence msc313e is built with DDR_TYPE=0x01.

## Vendor images
| file | build | |
|---|---|---|
| ipl-86927f94 | gd156225 QFN64MW | OpenIPC ships it for msc313e |
| ipl-4d40cf3a | gd156225 EFUSE | OpenIPC ships it for msc316 |
| ipl-4a6cddf1 | gd156225 512M1866 | external DDR3 |
| ipl-df0d1b68, ipl-b21a9c73 | gbf16da4 QFN64MW, EFUSE | |
| ipl-3e586147 | g125032b EFUSE | |
| ipl-a24cd9d8 | g0c706bb QFN64MW | no checksum |
| ipl-d798a66d | gfe85e62 EFUSE | next to an IPL_CUST g125032b (= cust-7bf5969f) |
| ipl-41bbb39b | gbf16da4 QFN64MW, DAMAGED | partly overwritten, sum fails |
| ipl-e4321bde | gbf16da4 EFUSE, DAMAGED | erased bytes from 0x3666 on, sum fails |

The dump of ipl-d798a66d is not a working infinity3 camera: flash 0 is an Anyka header (AKSH_240h6), the kernel is Linux
3.4.35 with console=ttySAK0. 0x4000-0x20FFF (IPL, IPL_CUST, MXP table) is left over from an earlier use of the flash
chip; UBOOT, DTB and KERNEL of its table hold other data. So it does not tell the part. IPL and IPL_CUST sums are good.

## DDR_SET: what differs between builds
| | 0 gd156225 (default) | 1 gbf16da4 | 2 g125032b | 3 g0c706bb | 4 gfe85e62 |
|---|---|---|---|---|---|
| boards | table A | A | own 02 03 06 07 | own, 07 = 06, 08 = 01 | A |
| spread clock, 04 05 | yes | no | no | no | no |
| bus settings (1012.60...) | full, 6F bit 1 | short, 10 = 7 | none | none | 17 = 3, 10 = 1, 69 bits 8 and 0 |
| size probe toggles 25BC | yes | yes | no | no | yes |
| BIST leaves 1 MiB out | yes | no | no | no | no |
| read calibration key 1012.6A | 00C0 | 00C0 | 11C0 | 11C0 | 00C0 |
| arbiter 1012.31 | 3010 | 3010 | 3010 | 2008 | 3010 |
| self-refresh exit | 1 ms waits | same | same | 10/100 us, more writes | 1 ms waits |
| blank fuses | 02 | 02 | 02 | (fixed 01) | 01 |

gfe85e62 is gbf16da4 but for its bus settings and the type for blank fuses: every other byte that differs is an address
that moved by 0x1C, or the version string.

## Functions of the IPL (addresses of ipl-86927f94)
| vendor | what | status |
|---|---|---|
| 0000 | reset: codes A001 A002, ACTLR.SMP, NSACR, CPACR, FPEXC | start.S (own copy) |
| 0088-0108 | CP15 context restore, nothing calls it | not ported, dead code |
| 010c, 01d8 | step trims by fuse, DDR trims | ddr.c |
| 01ac | first clocks | soc_clocks_init |
| 0364 | read DQS calibration, external DDR3 | train.c |
| 0614, 0654.. | size, BIST | train.c |
| 075c, 1710, 6b2c | DDR3, DDR2, external DDR3 set-up | ddr.c, one sequence with tables |
| 20e4, 2574 | arbiter, bus settings | soc.c |
| 2650, 26f8 | MIU wrapper, self-refresh in and out | ddr.c, resume.c (option RESUME) |
| 2858, 2904, 2a50, 2ae4 | CPU PLL, UTMI, clock switch, analog trims | soc.c |
| 2c20, 2c50 | IPL_CUST check and load | cust.c (option CHAIN_CUST) |
| 336c, 3388, 33f8, 3534-35dc | timer, delay, UART, prints | shared code, uart_init in soc.c |
| 5a64, 5abc, 5adc | QSPI read mode, MIU flush, halt | flash.c, bus.c, boot.c |
| 688c, 69f8, 6a0c, 6a78, 7418 | MMU on and off, cache clean, memcpy | flash.c, cpu.S, libc.c |
| 2e08, 4180-5894 | SD: host, card, FAT | not ported, below |
| 3608-3f18 | parallel NAND | not ported, below |
| 5af0-6840 | SPI NAND | not ported, below |
| 4f04 (g0c706bb) | NOR through the FSP | not ported, ours reads through the XIP window |

## Functions of IPL_CUST (03062cb7, base 23C00000)
| what | status |
|---|---|
| MXP table at 3000, 20000, 40000, 80000 | parts_mxp.c |
| UBOOT, or 0x30000 without a table; ZBOOT if its CRC fails | flash.c, parts_mxp.c; without a table 0x20000 first |
| xz, deflate (option INFLATE), stored | shared |
| SHA-256/RSA (1954), AES decrypt when byte 0x3F of the uImage is 'E' (1920) | option AUTH, auth.c |
| key within 20 ms | not ported: only chooses between U-Boot and the direct kernel boot |
| ZBOOT and KERNEL first, when 0012.04 or "MSBD" at 0x1E000 asks | not ported: kernel without U-Boot |
| SD, NAND | not ported, below |

Signatures: SHA-256 over the data without its uImage header, the signature right after the data, no padding.
Vendor bug, not copied: a key that is not zero leaves the signature pointer empty, so only fuse keys can work there.

## Differences on purpose
- Halt instead of going on with an unknown DDR type, no DRAM, a failed BIST. Read calibration has a time limit.
- The SD attempt that always comes first is not made. Its end state without a card is set (soc_sd_idle).
- 1410.07 and 1410.0B, the SD controller's own mode, stay at reset.
- SCTLR.Z is on at U-Boot's entry (shared MMU code), DACR 1 instead of 3. MMU and D-cache are off in both.
- g0c706bb: NOR by XIP, no FSP.
- The MIU flush writes 0 then 1, the vendor only 1 (shared bus.c).
- RSA: 8 result words are read, not 64. AES registers are cleared in another order.

## Storage, for a later pass
Order in the IPL: SD always, for a file IPL_CUST; if there is none, the source of 0038.70. IPL_CUST repeats this for U-Boot.
We have no NAND image or dump of this family.

### SD
- Host bank 1410, clock 1038.45 (slow 1C), pads 103C.50-55 (OEN bit 5, out bit 4), power 103C.17 low active, pulls
  101E.32 [12:8], mode 101E.08 bit 8 (bit 3 off), all-pads-in 101E.50 bit 15 off, card detect 000F.47 with 000E.28 bit 14.
- MBR: first entry with (status & 7F) == 0 and a type; 05, 0F, 85 are followed. FAT16 04 06 0E, FAT32 0B 0C, or no MBR.
- 8.3 name in the root directory, IPL_CUST to 23C00000. Sector buffer 0x42000000 (uncached view of DRAM).
- src/store/slot_infinity3.c does not set bit 5 of 103C.50-55. soc_sd_idle() clears it before soc_load(), so the slot's
  "on" list needs those six writes, else the pads stay driven low.

### SPI NAND
- Commands by the FSP (0016.60-6F). Data one of two ways: 103C.72 bit 0 = 0: BDMA (bank 1002, 02 = 4035) from the QSPI, no
  FCIE; 1: the FCIE decodes it (SPI2FCIE bank 100A: 00 = 1, 05/06 address, 10 mode, 11/12 spare address, 18 start, 22 bit 8
  ready, 30 = 0840; FCIE bank 1402 as below, ECC type 3, 2 KiB pages, 64 spare bytes, four 512-byte sectors).
- Set-up: 1004.02 = 20, 101E.50 = 0, 0017.7A = 1, 000E.35 = 0C, reset FF, status 0F C0 until ready.
- Read: 13 + 24-bit row, then status. The plane comes from the row and the geometry, into 0017.54 [11:8].
- Partition table: page 1, read to A000AA00: u32 sum of the bytes 4..1FF, at 0C u16 count, at 10 entries of 8 bytes: u16 first
  block, blocks, type, spares. Taken by position, from 0: 2 is IPL_CUST, 4 U-Boot. Only the low byte of the block is used.
- Without a good table: block 16 for IPL_CUST, 22 for U-Boot. An error moves on to the next block, three in all.
- IPL_CUST at most F000 bytes, U-Boot 40000 bytes to 23F00000.

### Parallel NAND
- FCIE bank 1402: 3F bit 0 reset (bits 4:2 answer), 40 48 49 50 57 timing, page and ECC set-up, 47 start, 51 bit 0 ECC error,
  60 events, 63 bit 0 clock, 64/65 data and 68/69 spare address, 43 44 45 command. Pads 101E.08 bit 0, clocks 1038.43, 1038.44.
- Driver state at 22FF8000, partition table 22FF8200, buffers 22FFA000, spare 22FFB000, page list 22FFC000.
- First a reset of the chip with each of a list of timings until it answers.
- CIS search: page 0 of rows 0, 20h, 40h .. (64 steps of 32 pages), 2 KiB pages, 256 spare bytes, ECC type 10. A page is good if it
  reads without ECC error and its first spare byte is FF.
- CIS page: 20 u32 sum of the bytes 24..31, 24 u16 spare, 26 u16 page, 28 u16 pages a block, 2C u32 flags (bit 0: only half the
  pages are used), 30 u16 ECC type, 60 u8 page of the page list, 6F u8 timing index from 2 on.
- Page list: 128 pairs of u16; the first of each is the page to read. Without the flag, page n is n.
- Partition table in the page of entry 1: u32 sum of the bytes 4..1FF, 0C u16 count, 10 entries of 8 bytes: u16 first block, blocks,
  type, spares. Types: 1 IPL_CUST, 4 KERNEL, 6 UBOOT (ZBOOT reads it too).
- Load: by type; blocks whose first spare byte is not FF are skipped. An ECC error goes on with the next entry of the same
  type. IPL_CUST F000 bytes, U-Boot 80000, KERNEL 400000.
- ECC code in 1402.50 [6:3] by type: 1-3 0, 5 2, 7 4, D 6, E 8, B 1, C 3, 8 5, 9 7, A 9. Sectors of 512 bytes for types up
  to 7, D and E, else 1024.

### eMMC
Source 08 only prints a message in the IPL and then runs what is in DRAM. Ours stops.

## Checks and results
- Register writes and waits, 8 vendor builds: 1584 cold starts and 320 wake-ups, 0 differ. 132 runs with forced types: 0 differ.
- Mutations: one table value, one wait, one bus setting: each caught.
- QEMU, U-Boot's entry against IPL + IPL_CUST, three machines: 0 differences but those listed above. U-Boot reaches its prompt.
- 13 flash contents (no table, bad U-Boot, ZBOOT, deflate, CHAIN_CUST ...) on each machine, serial load on msc316dm.
- Crypto engine writes against IPL_CUST for three lengths: the same but for what is listed above. Keys and results are made up.

64 KiB of IMI: shared nor.c, parts_cis.c and the NAND buffers at A0010000 and up can't be used here.

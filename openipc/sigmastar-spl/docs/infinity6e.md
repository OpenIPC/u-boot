# infinity6e: SSC30KD, SSC30KQ, SSC338Q, SSC339G (SDK "Pudding")

Nothing here was tested on silicon. Code: src/soc/infinity6e/, tools/profiles/infinity6e.py, tools/infinity6e_builds.py,
tools/infinity6e_handoff.py. Registers are written bank.index; address = 0x1F000000 + bank*0x200 + index*4.

OpenIPC ships g7ea8b71 (22944 bytes, md5 4662ada3; IPL_CUST md5 c50cf706), not gb434581 (f10807a5) as the brief says.
g7ea8b71 is not among the 54 images of openipl-vendor/infinity6e: it came from openipc. It is our default
(HW_REV=3). The three parts share one image; the package strap 101e.48 & F7 picks the DRAM:

| strap | DRAM | mode 1010.00 |
|---|---|---|
| 10 11 (18 19) | in-package DDR3, rate and x4/x8 by build | 0 |
| 20 21 | in-package DDR3-1866 | 2 / 4 |
| 22 23 | in-package DDR2-1066 | 3 |
| 37 3F | external DDR3, one or two chips; 103c.2c bit 0 marks a small variant | 0 |
| 00 30 | nothing in any IPL: vendor goes on without DRAM, ours halts "unknown package" | |

So a QFN88 part (strap 0x) cannot start with any IPL of this set.

## Options (default first)
HW_REV 3/2/1/0 (g7ea8b71, gb434581, g3a6f3e9, g85ea583), DDR_RATE 1866/2133/1200, DDR_X8, DDR_BOARD 0 four-layer,
1 six-layer, 2 older values, DDR_SPREAD, MIU_468, CPU_JTAG=1, PM_TRIM, FAST_INIT 0/1/2, RESUME, USB_RESUME, NOR_QUAD,
NAND, SD, EMMC, and the shared ones (AUTH, CHAIN_CUST, EFUSE_SERVICE, DISABLED_HALT, UART_LOAD, RESET_CAUSE, ...).
The strap does not say which rate a board needs; that is the vendor's choice of file, hence options.

| vendor build | ours |
|---|---|
| g7ea8b71 shipped | default |
| f10807a5, 5fc350b4 and 87ac4826 (signed) gb434581 | HW_REV=2 |
| 06d60dc8 / 87961eb8 / 4219564c / d36a9d88 / 54dcf341 | + X8 / 2133 / 2133 X8 / 1200 / 1200 X8 |
| a3cfdb11, 89226557 | + DDR_BOARD=1 |
| 0f851213 / bf498527 / a1e0e796 / bcda12a3 / 4df31df3 | + DDR_SPREAD / MIU_468 / CPU_JTAG=0 / PM_TRIM / RESUME |
| 598c5250 | HW_REV=1 DDR_RATE=2133 DDR_BOARD=1 |
| c5791f5a | HW_REV=1 CPU_JTAG=0 RESUME=1 |
| f0a98d30 | HW_REV=0 |
| edba1b02 3396ed61 133f8e71 54eb0831 59340c44 (dual-OS) | HW_REV=0 FAST_INIT=1 |
| 31f9dc17 / 4287fa73 | + USB_RESUME / 1200 X8 |
| 9b1802fc / f68baee8 | HW_REV=1 FAST_INIT=1 2133, BOARD=2 / X8 |
| 46f0b9a2, dcad3640 (fastboot) | HW_REV=0 FAST_INIT=2 DDR_BOARD=2 |
| 05fe94c3 b428f40f d55a46de | none: FAST_INIT=2 without RTC set-up and 0034.0f, strap 20 without its mode write |
| 7d4a3f37 | none: a later stage at another address, not an IPL |
| fd73d85b, b4c578d, the Anjoy MC800G's (SSC339G, strap 3F) | HW_REV=0 DDR_BOARD=1, the default of SOC=ssc339g |
The rest of the 54 are IPL_CUSTs.

## Differences between builds
- g85ea583: no 1034.03, no 1004.0f, no wait for RTC power. g3a6f3e9: 003f.07/08 |2 before &~4, no 1012.69 (size), no
  000e.21, no 1034.03/1004.0f. gb434581: 1011.2c where g7ea8b71 writes 1012.2c. g7ea8b71: also 1503.59 = 0180.
- g85ea583 and g3a6f3e9 do not test for one chip on 37/3F, do not size a restarted DRAM, do not repeat a failed BIST.
- FAST_INIT=1: 250 us instead of 1 ms after 1030.01, none after 1022.01, shorter DRAM waits, no BIST. =2: also CPU clock
  switched through a synthesiser at 1035, no size register, no 1523.46; its disabled-block rule stops at any of bits 4..7.
- 2133 on 37 with the six-layer set: 1010.7e/7f cleared before the FIFO reset.
- Dual-OS 2133 builds start the second core (1020.16 = BABE, 1020.13/14 = entry) and run the IPL on it: RTOS flow, not ported.

## Vendor IPL, function by function (g7ea8b71, a000xxxx)
| vendor | what | status |
|---|---|---|
| 0010, 23c0 | eFuse service the ROM's caller finds at +0x10, ten fields | option EFUSE_SERVICE, otp.c |
| 0078, 254c | start, main | start.S, init.c, soc.c, ddr.c, trim.c |
| 011c 01f8 09d4..0be8 | SHA-256 and RSA-2048 engine 1122 | option AUTH, shared auth.c, own auth.c for the lengths |
| 0334 0d90..0efc | FSP commands (NAND) | option NAND, shared spinand.c |
| 0340..03a0 049c 1c90 1cd4 1d14 1f68..2180 | SD/eMMC host 1413 | option SD, shared sd_host.c, sdmmc.c |
| 04e0 0548 0890 094c | SD clock, pads, power | shared slot_infinity6e.c |
| 03d0 | step a drive code, 5 bits | ddr.c |
| 03f8 | package strap | soc.c package() |
| 0c5c 0ca8 | MXP table in NOR | parts_mxp.c |
| 0d04 | BDMA from flash | nor.c, spinand.c |
| 0f30..0fa6 | console | console.c |
| 0fb8 12a8 | NAND partition, CIS | shared parts_pni.c, nand_cis.c |
| 1358 1454 156c | UART0 and PM UART, pads | soc.c uart_init |
| 15a8 15bc 1e1c | timer, delay, time stamps | cpu.c, bus.c, option BOOT_TIMES |
| 15f8 | DRAM size, one-chip switch | ddr.c ddr_size |
| 17e0 | DRAM reset sequence | ddr.c |
| 1e6c 1e8c | halt, MIU flush | boot.c, bus.c |
| 1ea8 | RTC isolation handshake | trim.c rtc_iso |
| 21f4 2254 22d8 | FAT | shared fat.c |
| 4ce0 4e4c 4e60 4ecc | page table, MMU, caches | cpu.c, cpu.S |
| 1e04 4f84 5130 51c8 | memcpy, memset | libc.c |

## Vendor IPL_CUST (23c0xxxx)
| vendor | what | status |
|---|---|---|
| 3cfc | main: straps, picks the device, checks, starts U-Boot | flash.c, uimage.c; or CHAIN_CUST starts the vendor's own |
| 0418 1158..12c4 1380 | NAND | option NAND |
| 0424..0484 0a6c 0ab0 16fc 193c..1dd4 | SD host | option SD |
| 09d8 099c 1740 18a0 | eMMC boot partition | option EMMC, shared emmc.c |
| 1e48 1ea8 1f2c | FAT | shared fat.c |
| 017c 0258 0df8..100c | signature | option AUTH |
| 04b4..08bc 0934 094c 0974 2000 2038 3118 3204 539c | xz | xz/ |
| 2098 2dc8 | raw deflate | option INFLATE |
| 2e00 | deflate while BDMA fetches the next 64 KiB from NOR | not ported: speed only, the result is the same |
| 0394 10cc | BDMA memory and flash copy | nor.c, spinand.c |
| 1080 | MXP | parts_mxp.c |
| 12f8..136e 1698 1a84 1ad4 1af4 30fc 3100 50c0..5140 51f8 5630 56c8 | console, delay, halt, flush, swap, MMU, copies | shared |
USB (strap 1000) has no code: see below. Dual-OS core start: not ported.

## Boot source 0038.70 & 10BE
- 02 NOR. 20 NOR after a card. 04 NAND. 10 NAND after a card. 08 eMMC 4 bit, 88 eMMC 8 bit. 1000 USB. Bit 0: check signatures.
- 101f.21 bit 0 set: do not try a card.
- USB: prints a line and writes 1004.00 = EB07. The mask ROM is expected to have put IPL_CUST at 0x23C00000 already.
- NOR: IPL_CUST offset from 0x14000008 if set, else an MXP table at A000 C000 F000 20000 40000 80000: 0x88-byte records,
  first and 30th must be valid, name at +0x20; else 0x10000. U-Boot the same, name UBOOT.
- SD: host 1413, clock 1038.43 (|1C 300 kHz, |18 fast), 1133.25 |80, pads 103c.12..17, mode 103c.67/68 |300, power 103c.25
  and 103c.10, detect 103c.11 bit 0 (0 = card), 101e.50 bit 15 cleared. 80 ms off, 80 ms on. MBR or bare FAT16/FAT32,
  files IPL_CUST (to 0x23C00000) and UBOOT.
- NAND: controller 100D/100E, 000e.35 = 8 and never faster whatever the CIS says. PNI in page 1 of blocks 0, 2, .. 8,
  types IPL_CUST 1, IPL 3, UBOOT 6, ENV 13. Without a table IPL_CUST in blocks 16 and 19, UBOOT in 22 and 25. A block whose
  first word is not FFFFFFFF in the spare is skipped; on an ECC error the backup partition is read.
- eMMC: the ROM leaves IPL and IPL_CUST in IMI, the IPL copies the second out. IPL_CUST: 103c.61 |= 9 (4 bit) or A (8 bit),
  48 MHz, boot partition to 0x23E00000, one retry.
- IPL_CUST header: "IPLC" (434C5049), 16-bit length at +8, sum of words at +C. The shared CUST_MAGIC is another family's.
- Signatures: IPL_CUST from its first byte, U-Boot without its 64-byte header; length not rounded; key always the fused one.
  0012.04 bit 2 is set once U-Boot passed.

## Not as the vendor, on purpose
1. RTC isolation handshake: the vendor repeats it forever if the RTC is dead, ours 1000 times and goes on.
2. DRAM that fails twice: the vendor calls it 64 MB and fails in the BIST; ours halts "no DRAM".
3. The restart of a dead DRAM ends in 1012.00 = 0F in the vendor even for sets that use 1F (2133, external); ours writes the
   set's own value.
4. Drive code 2d[7:4]: the vendor clears bit 7 of 1010.6f where it means bit 3; ours clears bit 3.
5. One-chip test, second sizing and BIST retry in every HW_REV and FAST_INIT level that has a BIST.
6. No card is probed unless SD=1, so 101e.50, 103c.10..17/25/67/68 and 1413.07/0b keep their reset values.
7. Branch prediction is on at the jump to U-Boot. A 128 KiB memtest runs after the BIST.
8. NOR quad set-up is the fastboot line's, without its write of SR1 bit 6 on GigaDevice parts.

## Checks
- compare.py, shipped image: 10 straps x 60 + 100 stress runs = 700 runs, 281724 events, 0 mismatches; 57 registers
  randomised. 5 stress runs differ only as in 3 above (compare.py words this as "overflows a field").
- infinity6e_builds.py: 30 vendor images, 3320 runs, 1293098 events, 0 mismatches. HW_REV 0 and 1 without the stress runs
  (difference 5). FAST_INIT=2 with fuses 1018.52/53 limited to bits 0..3, the vendor halts on the others.
- Resume: 60 runs each on 4df31df3 and c5791f5a, 40 on 31f9dc17. They found four wrong registers, now fixed.
- eFuse service: 4 operations x 120 places x 4 values, writes, waits and answers equal. Found a wrong field 0, fixed.
- Signature engine: same writes and same verdict on a good and a bad signature; the vendor reads 64 result words, ours 8.
- Disabled-block rule (DISABLED_HALT=1): 26 fuse values, the same ones halt. Unknown strap, dead DRAM and failed BIST halt with a
  message.
- Mutations: one PLL byte, one wait, one DRAM table value of set 0: 44, 44 and 28 of 44 runs fail.
- Handoff in QEMU, ssc338q ssc30kq ssc30kd: 10 CPU registers and 249/250 peripheral registers, 0 differences but 6 and 7.
- QEMU to the U-Boot prompt: the three machines from NOR and NAND; straps 11 21 22 37 3F; everything, nochain, CHAIN_CUST with
  the vendor's IPL_CUST, NOR_QUAD, all loaders together. sd_qemu.py with SD=1 on ssc338q: 7 cases, 0 failed.
- NAND=1 SD=1 CHAIN_CUST=1 from NAND through the vendor IPL_CUST: U-Boot prompt.
- Not checked here: eMMC in QEMU, NOR quad writes against the vendor's, a signed image from end to end.
- Unicorn: IT bits stay set after an IT block with a hooked access; the profile clears them (step()).

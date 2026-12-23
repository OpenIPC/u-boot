# infinity7: 4 x Cortex-A55, two DRAM channels, eMMC

Nothing here was tested on silicon. No QEMU machine either: the evidence is Unicorn, vendor against ours.
bank.index = 0x1F000000 + bank*0x200 + index*4. The code in src/soc/infinity7/a55/ is also pioneer5's.
Images (all g134795b): IPL 5f4dc265 (DDR4, 0x50D0) with IPL_CUST a13ab09c; IPL 07125b8b (LPDDR4, 0x51F0) with
IPL_CUST 91a01297. They come from the IPLX files of the vendor's U-Boot tree; no dump of a device exists here.

## What the chip is, and where that is known from
- Device tree: 4 x arm,cortex-a55, "spin-table" release at 0xA0028000, model "INFINITY7 EVB", memory at
  0x10_0000_0000. No SSC/SSD part number is in any file, so parts.mk has the family name and the DRAM type only.
- The CPU starts the IPL in AArch32 secure SVC with AArch64 at EL3 (the IPL_CUST ends in smc #0, BL31 is AArch64). Nothing in the
  vendor's stages touches NSACR, SCR or Monitor mode; from secure EL1 they trap to EL3.
- Next stage: both exist. infinity7_defconfig and _emmc are 32-bit (text base 0x24E00000), the Android one is
  CONFIG_SSTAR_ARM64. BL31 tells them apart by r3 = (uImage arch byte == 0x16).
- DRAM window 0x20000000..0x9FFFFFFF (2 GiB), all of it again from 0x10_0000_0000. IMI at 0xA0000000: image below 0x9000,
  times at 0xF000, stack from 0x18000.

## Hand-over
smc #0 with r0 = 0xA00A, r1 = BL31 (0x20040000), r2 = U-Boot, r3 = 1 for AArch64. BL31 is a TF-A image inside the
IPL_CUST at 0x120, 0x70C6 bytes; the kernel's tree reserves 0x10_0004_0000, 0x40000 for it. Its services: CPU on, with the others waiting for
1F204058 == 0xBABE and an entry at 0xA0028000.
Ours: CFG_BL31=1 (default) looks for a TF-A uImage (arch arm64, OS 25) in front of U-Boot, checks both CRCs, enters it the same way.
Without one a 32-bit U-Boot is entered directly in secure SVC (secondary CPUs then have nobody to start them) and
a 64-bit one is refused. The vendor's BL31 is not shipped with openipl.

## eMMC boot partition (first 512 KiB, read in boot mode)
IPL at 0 (length at +8, 24 bits); IPL_CUST at length + 0x100; U-Boot's uImage at + cust length + 0x100. Each
0x100 is the signature. Ours: IPL, optional IPL_CUST (skipped), optional BL31 uImage (padded to 0x100), U-Boot.
Straps 0038.70 & 54BE: 0408 eMMC 4 bit, 0088 eMMC 8 bit, 1000 USB, 4000 UART.

## eMMC host (bank 141A, 0x1F283400; index 3 of the vendor's table)
1. pads 1104.4F..59 = 09D5 (57 = 09E5, 59 = 09DA); 101E.50[15] = 0; 103C.61[5:0] = 1 (4 bit) or 4 (8 bit)
2. .0F &= 8E7F, then 2400, or 6400 with 101F.40[1]; 103F.25[6:0] = 0, 40; 1133.25 |= 20; 103F.25 |= 18
3. reset: .0C &= FFBF, .3F[0] = 0, **poll .3F & 0xC == 0xC** (12 ticks, 4096 times), .3F[0] = 1, poll & 0xC == 0
4. .01 = 0, .07 = 4, .0A = 0500, .0C = 0, .0B = 21, .09 = 200, .12 = .13 = 0, events cleared (.00 = 17, .0D = 3F)
5. CMD0 with argument 0 (.20..22 = 40, 0, 0); device reset: 103C.61 |= 10, 1104.59 = 09D5, .0E[1] = 1, [0] = 0, 5 ms,
   [0] = 1, 1104.59 = 09DA, 103C.61[4] = 0, 5 ms
6. boot read: .20..22 = FF40, FFFF, FA (CMD0 FFFFFFFA); .09 = 200, .08 = 400, .05/.06 = 80000, .03/.04 = DRAM offset
   (IPL 0x01000000), .0B = 23, .0C = 20C then 24C; wait .00[1], then .00[0]; status .0D & 3F. Two tries.
soc_emmc_setup() does 1 and 2; src/store/emmc.c with slot_infinity7.c does all of it.

## Functions of the IPL (addresses of 5f4dc265; 07125b8b has the same ones, moved after a0001B5C) and their status
| vendor | what | status |
|---|---|---|
| a0000134..a0000688, a00006d6, a0000740, a000081a | RSA-2048, SHA-256, signature check (1122) | option AUTH: shared auth.c |
| a0000894, a00009e8, a0000ae8, a0000b18, a0000d54, a0000de4, a0000e58, a0001b04 | eMMC host: base, events, wait, request, CMD0, device reset, host reset, state | shared emmc.c, sd_host.c |
| a00008c4, a00008d4, a0000934 | BDMA start, copy, fill | dram.c bdma_run |
| a0000998 | fuse field over two words | trim.c |
| a0000a1c..a0000a92 | console | console.c |
| a0000aa4, a0000abc, a0000da8 | timer, timeout, delay | bus.c |
| a0000f20 | DRAM size by tags at 32 MiB..64 GiB | dram.c dram_code |
| a0001240 | DDR driver trims | ddr.c soc_ddr_drive |
| a000144c, a00014b4 | switch off the two blocks a fuse disables (119A, 1198) | soc_disabled_off, on by default (DISABLED_OFF) |
| a000151c | version line | not ported: ours prints its own |
| a0001598 | boot time stamps, CNTPCT/6 at 0xA000F000 | option BOOT_TIMES |
| a0001604 | halt | boot.c |
| a0001624, a00017d8 | check and retry the DDR PLLs; the MIPS, system, USB PLLs | ddr.c phy_check, soc.c pll_check |
| a0001aac | flush the L3 bridge (1022.05, .10) | bus.c miu_flush |
| a0001ac8 | UART byte in, progress to 1004.01/02 | shared uart.c, serial.c |
| a0001b5c | eFuse service | option EFUSE_SERVICE: otp.c |
| a0001cd0 | everything else, below | init.c, soc.c, ddr.c, source.c |
| a000442c..a0004600 | caches: MMU table, off, on, invalidate, clean | cpu.c, start.S |
| a00046b4, a0004860, a00048f8 | memcpy, memset | libc.c |

a0001cd0 in order: stamps, clocks, fused-off blocks, part code to 1004.03, UART, reset cause, USB/system PLLs, MIU PLL, DDR (below), driver
trims, clock switch, fuse trims, DRAM size, BIST, boot source, IPL_CUST with its checksum, jump.

## Functions of the IPL_CUST (a13ab09c)
| vendor | what | status |
|---|---|---|
| 23c00044 | smc #0 | smc.S |
| 23c07244..23c07954 | RSA, SHA-256 | option AUTH |
| 23c079a4 | cache range | not needed: ours has the MMU on only while it unpacks |
| 23c079cc..23c07e60, 23c08e70 | the eMMC host again | shared emmc.c |
| 23c07a30..23c07a92, 23c07aa4, 23c07abc, 23c07db0, 23c07f28, 23c07f88, 23c07fa8, 23c07fc4 | console, timer, stamp, halt, flush, UART | as above |
| 23c08000..23c0816a, 23c08408, 23c08480, 23c08484, 23c08ec8, 23c08f06 | xz: range coder, LZMA2, CRC32, stream | xz/ |
| 23c08584 | raw deflate, uImage compression 9 | option INFLATE: shared inflate.c |
| 23c084d4, 23c08534 | version line, copies | not ported |
| 23c08ff0 | BL31 out, U-Boot in, checks, smc; UART and USB branches | uimage.c, bl31.c, source.c |
| 23c0a1dc..23c0a948 | memcpy, memcmp, memset, caches | libc.c, cpu.c |
USB (strap 1000) only prints and halts in the vendor's stages too. Ours says "USB loading is not supported".

## DDR
No training is done in software: no write leveling, no VREF search, no per-bit deskew loop, no microcontroller. All delays,
VREF and drive values are constants per DRAM type; fuses only correct the drivers. Per channel (PHY 1647/164C, control
1642/1645, Synopsys uMCTL2 at 0x1F354000/0x1F356000):
1. masters' .7F = 000D (requests closed); PHY PLL, checked against 103C.01 (0x66, or 0x60 with PHY .1D[9]) and restarted
   up to 20 times; PLL on
2. control .00 = 3, uMCTL2: SWCTL 0, DBG1 1, PWRCTL 1, then MSTR, timings, address map, DFI, ODT, QoS
3. lanes, DLL sequence at PHY .30 (CB CF CB C3.. C2, 1 ms, C0), pads, latch PHY .0F = 5, F, 5
4. reset released, DBG1 0, PWRCTL 0x100, DFIMISC 0x1070
5. both at once: control .10 = 1, DFIMISC 0x1050, 0x1051 (init start), mode registers by MRCTRL0/1, latch, .10 = 8000
6. masters' .5E = 0023, uMCTL2 ports +0x490..0x5F0 = 1
DDR4-3200: the controller sends the mode registers itself, from its INIT registers (0xDC on); software repeats MR0 only,
1D04 with DLL reset, then 1C04. LPDDR4-3733: all by software, MR11 44, 12 43, 14 43, 22 04, 13 40, 1 64, 2 36, 3 F2, then 11, 12, 14, 22
again for the other set point and MR13 00; MRCTRL0 = 18, SWCTL 1 only after the mode registers.
Driver trims: fuses 101F.60/61, sign and size per half, saturating at 0 and 15, to PHY .23..29 and .0D. LPDDR4 takes the .0D trim from the other half.
Size: BDMA fills 16 bytes at each power of two, reads back what survived: 32 MiB..64 GiB, code to 1659.03[15:12].
The two IPLs differ in the tables, the trim half and the mode register order, nothing else.

## Checks (profile tools/profiles/infinity7.py, full chain tools/infinity7_board.py)
- tools/compare.py, 60 runs each, ordered writes and delays, 72 registers randomised, sizes 32 MiB..64 GiB, fuses, PLL
  retries: DDR4 109443 events, LPDDR4 112770 events, 0 mismatches.
- Full chain, vendor IPL + IPL_CUST against ours, to the smc: SMC arguments, mode, U-Boot, BL31's 256 KiB, last value of 815 and 765
  registers; 32-bit and 64-bit U-Boot: 0 differences. Left out: post codes, the last BDMA's registers, the eMMC host but its .0F.
  With `--driver` our boot-partition read goes through src/store on a modelled eMMC host.
- 16 cases beside the straight path: no BL31, 64-bit without BL31, flipped bits in BL31 and U-Boot (header, data), empty partition, no driver, USB
  and unknown strap, UART load good and flipped, CHAIN_CUST into the vendor's IPL_CUST: each ended as intended, with its own message.
- eFuse service, 682 calls against the vendor's: equal but for 93 writes that ours refuses on purpose.
- Mutations: 13 single faults (both families) all caught, 4 unchanged controls clean.

## Found on the way
- **Unicorn 2.1.4 skips an instruction** after an IT block that has a hooked load or store: the IT state of the access
  stays in the CPU. The vendor's 1133.25 |= 20 went to the eMMC host instead, and the xz decoder failed under
  the DRAM write hook. The profile clears the state after each hook. tools/emu.py needs the same for all families.
- The model found a wrong bank in soc_emmc_setup (1410 for 141A).

## Deliberate differences
- Fused-off blocks do not halt (DISABLED_HALT=1 does); the two that can be switched off are.
- eFuse writes: the vendor lets offset == length through, one word past the field, and drops offset bits 1:0. Ours refuses both.
- A PLL that never locks halts with a message.

## Open
- Neither the host model nor the read timing says anything about a real eMMC.
- The weak soc_bootpart_* in bootpart.c are for builds without emmc.c; they and soc_emmc_setup can go once the driver is proven.

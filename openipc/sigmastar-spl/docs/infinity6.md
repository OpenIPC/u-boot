# infinity6: SSC323, SSC325(DE), SSC327DE

Nothing here was tested on silicon. Read infinity6b0.md first: same code but init.c, tables.c, soc.h.
Images: IPL dd5ffd05 = g46f4be6 (SDK, OpenIPC ships it), 54bb7ad6 = the same for DDR3-2133, 58f1611d = g2cd6de2,
3d26db28 = gf94373c, 7b5414d9 = g1cfaee6, a963de26 = gf1d3932 (with SD loader).
IPL_CUST 900ff12d (g46f4be6) 1c9bd1e4 (g047151c, SD) 268071b3 (gf1d3932, SD) 87072cfe bd2f9f91.

## Functions of the SDK IPL
| vendor | what | status |
|---|---|---|
| a000010c, a00002b4..a00003d0, a00005c8, a0000610 | FSP and NAND commands | shared spinand.c |
| a0000122, a00001d0, a0002eb4.. | memcpy, memset, sums | libc.c |
| a0000160..a00001b4, a0000b7c | RSA and SHA engine, signature | option AUTH, same writes |
| a000021c | NAND data by BDMA | shared spinand.c |
| a0000418..a00004ca | console | console.c |
| a00004dc, a00004f4, a000052c | timer, delay, time stamps | cpu.c, bus.c, BOOT_TIMES |
| a000059c, a0002d14 | halt, cache clean | boot.c, cpu.c |
| a000080c | partition with bad blocks | shared parts_pni.c |
| a0000d34 | main, as in infinity6b0 but in another order | init.c with infinity6b0's soc.c, ddr.c |

SD card: gf1d3932's IPL and two IPL_CUSTs first look for a card (host 1410, 101e.08/32, 103c.50..55/17, 000f.47,
000e.28) and boot from it. src/store/sdmmc.c and slot_infinity6.c (another agent) are that; not linked here.

## DRAM settings (DDR_SET)
Packages 01 02 05 (SAR pads) 0A 0B (PM pads). DDR2 (01, 05) is the same everywhere.
- 0: DDR3-1866 of g46f4be6, g2cd6de2, gf94373c, gf1d3932. Newest and most common, default.
- 1: g1cfaee6: the values infinity6b0 uses, voltage level 3 for DDR3.
- 2: DDR3-2133 image: level 3 for all, MIU PLL (2c,2).
Nothing in the chip says which one a board needs: a board with g1cfaee6 or the 2133 image may want its own set.

## Differences between builds
- Order: g46f4be6 and g2cd6de2 are the same code. gf94373c and g1cfaee6 have infinity6b0's order; compared as the
  DRAM part in order and everything else by the value each register byte is left at.
- Arbiter limits 1012.21/31/41: gf94373c 0c04; g1cfaee6 21 = 3010; ours FF10/3010 as the SDK. Both also set 2c=3000.
- Wait after the clock switch: 100 ms, in gf94373c and g1cfaee6 1 ms: option CLOCK_WAIT_MS, default 100.
- gf1d3932 waits up to 30 times longer inside the DRAM part and has its console on other pads (103c.15, 101e.53).
  Compared without the lengths of its waits.
- g1cfaee6 stops at fuse 0020.07[7:6] = 1 or 2; the others have no such check. Option DISABLED_HALT.
- No UTMI current trim (1421), no 0020.03 write.
- NOR: the SDK copies with the CPU; gf94373c and g1cfaee6 with BDMA, as ours.
- NAND never faster than 54 MHz in any of the 11 images, whatever the record says. Ours too (SOC_NAND_FAST 0).

## Checks
As for infinity6b0: 6 builds, 5 packages, 0 mismatches; resume 10 runs; QEMU ssc325 (5 packages), ssc325de, ssc327de, no
machine for ssc323 (same image as ssc325). NAND: packages 05 and 0B on ssc325.

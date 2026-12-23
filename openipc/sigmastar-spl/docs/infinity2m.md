# infinity2m (SSD201 0x1D, SSD202D 0x1E, SSR621Q 0x1B, 256 MB NVR 0x1F)

Nothing here was run on silicon. Vendor files: openipl-vendor/infinity2m.

## Code lines
| line | IPL | IPL_CUST | packages it knows | DDR types |
|---|---|---|---|---|
| SDK g6759541 | bab18396; signed 9b2c8ce3, 91247df3 (1200 MHz), 00b3b8a9 (non_mxp); fastboot f51618ac, 0ba44300, e1c3aa4f, 7d405144, feb8da34 | 4eda5b87, 4262a413 (SIGN.AES), e74ef649 (SIGN), 4e8f56d4 (non_mxp), fastboot cbdaa9f8, e7c50299, a292bec4 | 1d 1e | DDR2 64M, DDR3 128M |
| XM gf77b33a | d7dcee1f | c69b0983 | 1b 1d 1e 1f | + DDR3 256M (1b) |
| NVR g8e04b60 | 3f9b8075 | 79c4a982 | 1d 1e 1f | DDR2 64M, DDR3 128M type (size is probed) |

Default of our image: 1d, 1e SDK; 1b XM; 1f NVR. DDR_SET=1/2/3 forces one line (1b is always XM).
There is no DDR training in any of them: static tables, size probe by aliasing, BIST.

## IPL functions (addresses of bab18396; the others have the same ones)
| function | status |
|---|---|
| 0000 head, stack, CPACR, NSACR, FPEXC, ACTLR.SMP | done: start.S (shared), smp_on() |
| 0088 context restore, called by nothing | not ported: dead code |
| 014c MMU on; 02ec/0300/036c cache flush, MMU off | shared code: uimage.c map()/mmu_on, cpu.S. Ours does not run on DRAM or MMU before U-Boot is loaded |
| 08f0, 3ca0 libgcc division; 09dc byte copy | not needed |
| 0a50 fuse_wide, 0a7c fuse word | done: soc.c fuse(), fuse_wide() |
| 0b40 BDMA copy | done: nor.c; spinand.c (shared) |
| 0c00..0e64, 110c..1238 SPI NAND commands, ECC, bad block | shared code: spinand.c |
| 0ea0 log2, 0eb4 boot time stamp | shared: log.c |
| 0f14..0f8a UART print, 1094 halt | shared: console.c, boot.c |
| 0f9c PNI lookup | shared: parts_pni.c, NAND_PARTS_OLD |
| 10c0 assert print | not needed |
| 12a0, 1570 timer, delay | shared: bus.c |
| 12b8, 12f4, 139c, 1468 FSP for NOR (wait, id, status) | done: nor.c |
| 15ac main: pads, clocks, UART, reset cause, DDR, bandwidth, USB PLL/UTMI, CPU PLL, clock switch, trims, disabled features, size, BIST, strap | done: soc.c, ddr.c, trim.c, init.c, flash.c |
| main: load IPL_CUST from NOR/NAND, sum, jump | replaced by loading U-Boot; option CHAIN_CUST (cust.c here: 32-bit sum, IPLC or IPLN) |
| XM/signed: 09b8..109e SHA-256/RSA-2048 | option AUTH, shared auth.c |
| XM: 0420 memcpy, 1e.. uart init, 21f0 DDR3 256M table, 26bc NAND clock | done |
| XM: 1394, 145c, 14bc, 1654, 175c per-chip NAND continuous read | shared store's business (CFG_NAND_CONTINUOUS) |

## IPL_CUST functions (addresses of 4eda5b87)
| function | status |
|---|---|
| 0058 time stamp; 0924 MIU flush (1022.05, poll 1022.10 bit 12); 0940..09b6 print; 0ae4, 0b10 halt | shared |
| 00b4..021a, 1218..1c0c inflate, XZ | shared: inflate.c (option INFLATE), xz/ |
| 0544..059c byte swap, mxp helpers; 0ac4, 0ad4 "not implemented" stubs | parts_mxp.c; stubs not ported |
| 0618..0910, 0b5c..0cf0 SPI NAND | shared: spinand.c |
| 09c8 PNI | shared: parts_pni.c |
| 1c14..1c4c uImage header, CRC32 | shared: uimage.c |
| 1d38 main | done: nor.c + uimage.c; NAND flash.c hooks |
| 2fac..302c cache flush, MMU off | cpu.S |
| 30e0..3678 memcpy, memset, division | libc.c |
| signed: AES bank 1122 regs 50..6F, 79, 7F | option DECRYPT, auth.c here |
| fastboot: load env, KERNEL, ramdisk, bootargs, run kernel | not ported: starts Linux without U-Boot, the opposite of what this image is for. Its hardware set-up is the normal IPL's minus the BIST, = BIST=0 |

IPL_CUST adds no hardware state on NOR besides the MIU flush. On NAND: the clock, strap mailbox and QSPI writes below.

## Second core, GIC, monitor
No image has the core-1 boot registers, a WFE/SEV, a GIC address or an SMC: core 1 stays where the
boot ROM left it, the GIC is untouched, U-Boot starts in secure SVC. Ours the same.

## eFuses
Word n = 0020.{04,06,08,0A,16,18,1A,1C} (+1 for the high half) for n & 7; 0020.03 bit 8 selects words 8-15.
word 0 [18:16] disabled-feature code, [20:19] strap ("wide" when 0 or 3), [22:21] region.
word 2: P1 USB rterm [3:0], valid 4, bandgap [15:10], valid 26. word 3: Ethernet [4:0] [9:5] [13:10] [19:16],
valid 20, MIPI [15:14]. word 13/14: USB P3/P2, HDMI, MIPI. word 15: TX current 3 x 7 bits, valid in bit 7 of each.
DDR drive drvp/drvn: codes 1..7 = -1 -2 -3 0 1 2 3, and zq.
SAR: no trim in any image.

## Signing
* IPL_CUST: IPLN header, u16 at 0x10 KEYN size, u16 at 0x12 KEYAES size; keys at size-aes-n and size-aes.
  RSA signature at `size`. SDK takes the key out of the very image it checks, so anyone can sign; XM checks
  the key first with a signature at size+0x100 and the fused key. All vendor files here have sizes 0.
* U-Boot: signature over the payload without the 64-byte header, SDK rounded up to 16, at its end.
* 'E' as the last byte of the uImage name: AES with the fused key and NO signature check.
* AES: SDK key select 0x40, ECB (0x300); XM 0x20, ECB; NVR 0x20, 0x2300.
* Fuse: strap register 0038.70 bit 0. After success 0012.04 |= 4.

## SPI NAND
* Banks: FSP 0016, QSPI 0017, BDMA 1002, chip select by hardware. Strap 0038.70 bit 2 (NOR bit 5).
* Set-up: 1004.02=0x20, 101e.50=0, 0017.7a=0, 000e.35=8. Clock: 1038.6d &= ~0x20 (SDK only), 000e.20 high byte
  = 0x18 SDK / 0x10 XM, NVR, then |0x40; 000f.01=0x1011.
* Page 0 of block 0 (copies at blocks 0..8 step 2): MSTARSEMIUSFDCIS record -> 0xA000A000; page 1: PNI -> 0xA000AA00;
  spare bytes 0xA000A800. IMI is taken as 64 KiB.
* Record: 0x20 spare, 0x22 page, 0x24 pages/block, 0x28 blocks, 0x2A planes, 0x2E U-Boot block, 0x2F/0x30 IPL blocks.
* PNI: u32 byte sum of 0x04..0x1FF; u16 count at 0x0C; records of 4 u16 from 0x10: block, blocks, type, spares.
  Types 1 IPL_CUST, 3 IPL, 6 U-Boot, 13 ENV, 32 CIS. The backup is the next record of the type.
* Without a valid PNI: U-Boot at 0x16, backup 0x1C, 2 spares (or record bytes 0x2E and +6).
* Bad block: first spare byte of the first page != 0xFF -> next block, up to `spares` times, then the backup
  partition; an uncorrectable page goes to the backup partition at once.
* Planes: column bit 12 on odd blocks. Idle 0017.7d: 0x3800 SDK/NVR, 0x1800 XM.
* Build with NAND=1; soc_nand_setup/soc_nand_clock are in flash.c. Without it a NAND strap stops with a message.
* Shared store writes 0017.67 = 0x4000, which no infinity2m image does.

## Deliberate differences
1. A bad U-Boot CRC stops; the vendor prints and starts it.
2. No DRAM found stops; the vendor goes on with 64 MiB. An unknown package stops; the vendor goes on without DRAM.
3. Quad enable is written only when not set, keeps the other status bits, is read back; quad reads only then.
   The SDK writes SR1=0x40 to Winbond (the bit is SR2 bit 1) and uses quad reads on unknown chips.
4. No halt on fused-off features or region (DISABLED_HALT=1 brings the first back); clock gating for them stays.
5. The key for U-Boot and IPL_CUST is ours or the fused one; one inside IPL_CUST only if the fused key signed it.
6. 'E' images are refused under AUTH unless DECRYPT is set, since they carry no signature.
7. MMU and caches are used only while unpacking; branch prediction stays on (SCTLR.Z).
8. MXP: two records must be right before a table is believed; else 0x20000, then 0x30000.

## Checks
* tools/infinity2m_compare.py: 13 builds against all 11 vendor IPLs, ordered writes and delays.
* tools/infinity2m_handoff.py: state at U-Boot's first instruction, NOR and NAND.
* tools/infinity2m_crypt.py: writes to the crypto engine. NVR's AES mode is from reading only.
* Unicorn 2.1.4: an IT block with a hooked store that ends a page breaks the next instruction. The soc is
  built with -mrestrict-it, which avoids such blocks.

## Found on the way
* this repository's ssr621q NAND image is built with the SDK IPL/IPL_CUST, which do not know bond 0x1B and do not
  set up DRAM for it (QEMU trace: no write to 1010..1013). It boots in QEMU only. Its NOR image has the XM ones.
* src/store/uart.c has no .init and nothing calls xz_crc32_init() before it: the header CRC is always wrong when
  serial is the first device tried. Worked round in flash.c here; infinity6e, mercury6 and ifado look the same.

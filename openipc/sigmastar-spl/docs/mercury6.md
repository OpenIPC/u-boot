# mercury6: SSC359G / MSC359G, SSM613D/Q, SSM616D/Q, SSM633Q, SSM650G

Not tested on silicon. Register names are bank.index, address = 0x1F000000 + bank*0x200 + index*4.

## Vendor images

| set | version | IPL | IPL_CUST | packages (101e.48 & 0xF7) |
|---|---|---|---|---|
| 0 | ga0090c8 (MC-D80, shipped by OpenIPC) | ipl-9b5265c1 | cust-cfd88122 | 00 01 10 11 27 30 31 |
| 1 | g8dc66fe | ipl-76ee00a6 (damaged) | cust-237b3ed7 (damaged) | 00 01 11 27 30 31 |
| 2 | g30af48a | ipl-42937056 | cust-aebf37ab | 01 27 31 |
| 3 | g9154ea4 (internal DDR3-1866) | ipl-9ef07d5c | cust-61d4773a | 00 01 26 27 31 |

**Both g8dc66fe files in openipl-vendor/mercury6 are damaged.** Every CR of a CR LF pair is missing, so
all code and tables behind the first one are shifted; the header CRC-16 does not match. With the CRs
put back it does (0xa3a2, 0xa550).

Header sums: CRC-16 in sets 0, 1, 3; a 16-bit word sum in set 2.

## What differs between builds

| | 0 | 1 | 2 | 3 |
|---|---|---|---|---|
| internal DDR | 2133 | 2133 | 2133 | 1866, own timings |
| last mode word 1010.00, D / Q parts | 0a / 0c | 02 / 04 | - / 04 | 02 / 04 |
| 1010.00/0c before it | 8, 2000 | 2010, 0, 0 | same as 1 | same as 1; bond 26: 8, 2000 |
| MIU PLL internal | 300 (10, 11: 266) | 300 (11: 266) | 266 | 300 |
| MIU PLL external 27 | 468 | 468 | 468 | 468 |
| skews of bond 27 | first set | first set | second set | second set |
| ODT 1010.44/45 for bonds 0, 1 | yes | no | no | yes |
| 000e.64 bit 0 in the PMU trim | yes | no | no | yes |
| pads 003f | 06 04 07 05 | same | 0c 08 | 04 05 |
| 103c.60 | - | yes | yes | - |
| training of bond 27 | yes | no | no | no |
| 2 GiB probe | no | no | yes | no |
| resume | all but 10 | 27 only, older | no | no |
| GIC, only when 001e.01+1 == 1 | yes | yes | none | another one |
| fused-off blocks accepted | f1c | f18 | none | f1c |
| 101f.71[13:12] = 1 or 2 halts | yes | no | no | no |
| SPI NAND probe before the strap is read | yes | no | no | no |
| W25Q128 at 104 MHz, quad | no | no | no | yes |

Set 3's GIC: GICD_CTLR 0x17 (set 0: 0x37), priorities 0x80, ICFGR1 = 0, ISENABLER0 = ~0 for both
redistributors. Linux programs these itself. All our sets use set 0's sequence.

## CPU state

Entry: SMPEN in CPUECTLR, NSACR bits 10 and 11, CPACR 0xF00000, FPEXC.EN. **The mode is never
changed**; QEMU's ROM stand-in enters in Monitor mode and U-Boot is entered in it. The shared start.S
forces SOC_CPU_MODE, so mercury6 has its own. No ICC_* register is written.

## Functions

Addresses of set 0's IPL; the other builds have the same ones elsewhere. IPL_CUST repeats most of them.

| at | what | status |
|---|---|---|
| 0010 | eFuse service entry | option EFUSE_SERVICE |
| 0078.. | entry, CPU set-up | done, start.S |
| 018e-0670 | 1122: AES/SHA/RSA engine | shared auth.c (AUTH), in software |
| 0694-08b6 | memcpy, division, string helpers | shared libc / not needed |
| 08cc-0942 | UART output, hex | shared console |
| 0954, 096c | timer, delay | shared bus |
| 09a8-0cc8 | FSP: run, poll, page read, reset, get/set feature | storage agent, spinand.c |
| 0d18 | log2 | not needed |
| 0d2c | prints the NAND ID | not needed |
| 0de8 | DRAM size, 16-bit fallback | done, train.c |
| 0fa0 | drive code step | done, step_code |
| 0fc0 | self-refresh exit | option RESUME, resume.c |
| 1198, 1704 | DDR: internal / external / resume variants | done, one sequence in ddr.c |
| 1c38 | read training | done, train.c |
| 22e8 | MXP record check | done, parts_mxp.c |
| 2350 | boot time stamps | shared log |
| 23b8 | halt | shared |
| 23d8 | MIU flush | shared |
| 23f4-264c, 243c | writes a new SNI/PNI page: ERASES flash | not ported: nand_write.c is the storage agent's |
| 2738 | NAND clock and pad drive | done, soc_nand_clock |
| 29bc | BDMA or CPU copy from the flash window | done, nor.c; NAND: storage agent |
| 2a78, 2d10, 2ff4, 306c, 30ac, 316c | NAND page read, partition read, PNI, CIS search | storage agent |
| 3208, 321c | header checks | shared |
| 322c | loads IPL_CUST by strap | replaced: U-Boot is loaded directly; CHAIN_CUST is an option |
| 36e4 | eFuse read and write | option EFUSE_SERVICE, otp.c |
| 3878 | main: clocks, pads, trims, write training, BIST, GIC, gating | done, soc.c trim.c train.c gic.c |
| 641c-6bac | MMU, cache, memcpy, memset | shared uimage.c and bus.c |
| set 2 12dc | 2 GiB through the remap table | option DDR_2G (on in set 2) |
| set 3 1c98, 19ec, 1ab8, 1b64 | W25Q128 set-up | option NOR_QUAD, only the one chip the code accepts |
| set 3 main | "clock ratio" warning | not ported: a message |

IPL_CUST only (set 0): 1036-1460 sha/xz helpers, 1e7c inflate, 2be0-2fe8 xz, 3ae4 main. It changes no
hardware state on NOR. On NAND it repeats the clock and pad set-up. Sets 1 and 3 add eMMC (below).

## Vendor bugs not copied

- Drive trim from 101f.55[15:12], last code: writes `1010.6f & ~0x80 | msb << 3`, so an old bit 3 stays
  and bit 7 is lost. Ours clears bit 3.
- Read skew above 15 is ORed into the next bit's field. Ours holds it at 15.
- Write training: a bit's centre below its lane pair's coarse step gives a negative fine step whose sign
  bits fill the fields above. Ours holds it at 0.
- Write training that fails leaves the last step of the sweep in the registers. Ours puts the package's
  table back.
- eFuse write with an offset equal to the field length writes the word behind the field; op 3 reports
  success and does nothing. Ours refuses both.
- No DRAM after the second try: the vendor goes on as if there were 64 MiB. Ours halts.
- Set 0 sends reset, GET FEATURE and page reads to whatever flash is there, also a NOR. Ours keeps only
  the three registers this leaves changed: 101e.50 = 0, 0017.7a = 0, 000e.35 = 8.

## NOR

Read through the window at 0x14000000, 54 MHz (000e.20+1 = 0x14, then 0x34), in the read mode the ROM
left. BDMA: 1002.01 = 1c, .02 = 4035, .03 = 0, .04/05 source, .06/07 DRAM offset, .08/09 length
(16-aligned), .00 = 1, wait .01 bit 3. When 001e.00 is F4 and 001e.01 bit 8 is clear the vendor copies with
the CPU ("CPU read"); ours too. QEMU is in that case, so BDMA was only checked in the register model.

MXP table: searched at A000, C000, F000, 20000, 40000, 80000; records 0 and 0x1D must be valid. Record:
0x88 bytes, "MXPT", version, type at +5 (0 ends), format at +6, offset u64 at +8, size u64 at +0x10, name at
+0x20, "TPXM" at +0x7C.

Layouts: OpenIPC has MXP F000, IPL_CUST 10000, U-Boot 20000, environment 40000. Stock MC-D80 has IPL_CUST at
8000, KEY_CUST 1F000, U-Boot 20000, environment 3F000. The IPL limit is 0x8000 so that both fit.

The stock U-Boot's header stages the compressed image at 23F00000, 1 MiB above its run address.

## Boot source, 0038.70 & 0x14BE

0x02, 0x20: SPI NOR. 0x04, 0x10: SPI NAND. Bit 3 (sets 1 and 3 only): eMMC. 0x1000: USB, where the
vendor only prints and uses what the ROM left in DRAM. Bit 0: authentication wanted.

## SPI NAND

The store is the shared one, NAND=1; its notes are in spinand.md. Below is what the vendor does here.

- FSP bank 0016: 60-65 write bytes / read bytes, 6a write sizes, 6b read sizes, 6c control (7 = one command
  with chip select and interrupt; 8007 = write enable first), 6d start, 6e done, 6f clear, 75/76 = 0.
  QSPI bank 0017: 70 (17 idle, `dummy | 10` for a read), 72 read mode, 7a = 0, 7d = 1800 (chip select hold).
  FSP completion is polled 10000 times.
- Before use: 1004.02 = 20, 101e.50 = 0, 0017.7a = 0, 000e.35 = 8, reset FF, then GET FEATURE C0 until bit 0
  clears, 10000 tries.
- Status C0: bit 5 set is an uncorrectable error (0x80), bit 2 erase fail (8), bit 3 program fail (0x10).
  These are the generic tests; per-chip masks follow the ID.
- Clock (byte 000e.20+1, then |= 0x20), from the SNI's MHz field:
  54-85: 0x14. 86-103: 1038.6d &= ~0x20, 0x08. 104-107: 1030.01 = 0, 1039.00 = 7627, .01 = 42, .27 = 1,
  .36 = 0, 0x04. 108 and more: 0x0C. From 86 MHz on 003f.14 |= 0x80, pad drive.
- CIS: page 0 of blocks 0, 2, 4, 6, 8, skipping bad ones (spare byte not FF). "MSTARSEMIUSFDCIS" at 0,
  SNI record behind it at 0x10. Blocks' pages from 2 on hold a list of SNI records in 0x200 steps,
  each with the magic; the one whose ID matches is used. **Set 0 then erases the CIS block and writes the
  found record back.**
- Image in IMI: SNI at A0010000 (record at A0010010), PNI at A0010A00.
- PNI: page 1 of the CIS block, 0x200 bytes: u32 sum of bytes 4..1FF, u16 count at 0x0C (< 0x3F), entries of 8
  bytes from 0x10: u16 block at +0, u16 type at +4, u8 number of spare blocks at +6. The backup copy's block
  is the +0 field of the entry that follows. Types used: 1 IPL_CUST, 6 U-Boot.
- Without a valid PNI: type 1 at block 0x10, backup 0x13, 1 spare; 6 at 0x16 / 0x19, 2; 8 at 0x4A / 0x72, 9;
  type 0x10 at 0x2A / 0x3A, 6.
- Reading: a bad block moves on to the next while spares last, then to the backup copy; an
  uncorrectable page goes straight to the backup; without a backup "load ERR".
- Two-plane chips (SNI +0x1A set): column | 0x1000 in odd blocks.
- Continuous read for GigaDevice C8 and Macronix C2 by ID, Micron 2C with page read cache 30h/3Fh.
- Not covered in detail: the ID exceptions in IPL_CUST's main (C8 and C2 lists).

## eMMC (sets 1 and 3)

- IPL: the ROM has loaded the IPL and IPL_CUST into IMI together. IPL_CUST is copied by BDMA (1002.02 = 4140)
  from A0000000 + IPL size + 0x100 to 23C00000.
- IPL_CUST: `strap & 0x14BE` 8 is the controller at 1413; 0x408 or another value with bit 3 is 1410.
  Pads: 101e.50 bit 15 off, 103c.67 &= 0x88FF, 103c.68 &= 0x8FFF, 103c.61 &= 0x8C00, then 103c.61 |= 0x11
  (1413), 0x4040 (0x408) or 0x4100 (other 1410). For 1413 also 1419.1a = 0, then |= 0x400.
  Clock: 1038.43 (1413) or 1038.45 (1410), low 7 bits = 0x40, 1133.25 bit 7 or bit 3 on, then |= 0x18.
  Timing: 1413.0f or 1410.0f = 0x6400, or 0x2400 when 1018.36 bit 1 is clear.
  Card reset line: 103c.61 bit 4 (1413) or bit 14 (1410) and 141x.0e bits 1, 0 with 60000 ticks low.
- Reads are in eMMC boot mode: argument FFFFFFFA, blocks of 0x200, DMA registers .03-.08 with the DRAM
  address, start .0c, status .00 bits 0 and 1, errors in .0d & 0x3F, 1000000 polls of
  12 ticks, one retry after a reset and 60000 ticks; on failure .37 bit 0 off and halt. U-Boot follows
  IPL_CUST in the boot partition, at the next 0x200 boundary.
- The values of this section come from the decompilation only; nothing was run.

## USB

The strap 0x1000 prints a message and takes the image from DRAM. There is no USB driver in any build.

## Tools

- tools/profiles/mercury6.py: register model. **Unicorn 2.1 leaves the IT state set after an IT block with a
  hooked memory access**, which skips or breaks later instructions. The profile clears it. Other
  families' profiles may meet the same with new compiler output.
- tools/mercury6_builds.py: all four builds. tools/mercury6_check.py: eFuse service, NOR and MXP.
  tools/mercury6_handoff.py: state at U-Boot's entry in QEMU.
- mercury6_handoff.py wants the image with the vendor's IPL and IPL_CUST (u-boot-ssc359g-nor.bin) and refuses others.
- `make all OUT=x` builds every SoC into x, each over the last one. Use `make all` without OUT.
- QEMU's sweep BIST takes about half a second, so package 0x27 needs minutes there.

## Results, 2026-12-23, not tested on silicon

| check | result |
|---|---|
| ga0090c8, set 0 | 734 runs, 1826895 events, 0 mismatches; 363 only by the exact rules for vendor overflow or give-up |
| ga0090c8, resume | 434 runs, 509188 events, 0 mismatches; 95 by the rules |
| g8dc66fe, set 1 (restored image) | 290 runs, 120536 events, 0 mismatches; 59 by the rules |
| g30af48a, set 2 | 146 runs, 540713 events, 0 mismatches; 42 by the rules; GIC not compared |
| g9154ea4, set 3 | 242 runs, 99185 events, 0 mismatches; 53 by the rules; GIC not compared |
| every bit of eFuse words 50-5C, two bases | 416 cases, 0 differ |
| fused-off bits, all sets | 380 cases, 0 differ |
| eFuse service | 147 requests, 0 differ, 13 refused by ours only |
| NOR and serial boots, register model | 32, 0 wrong |
| NOR_QUAD against g9154ea4 | 12 of 12 same |
| QEMU handoff, bonds 00 01 11 30 31 / 27 | 253 / 257 registers, 0 unexpected differences |
| QEMU, U-Boot prompt with bdinfo | 10 images (default, options, sets, no table) and bonds 00 01 10 11 26 27 30 31 |
| mutants | 9 of 9 caught; two of them need 12 runs and 60 stress seeds |

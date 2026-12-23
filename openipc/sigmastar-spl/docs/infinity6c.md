# infinity6c: SSC377, SSC378 (Cortex-A7): every vendor build against src/soc/infinity6c

Images: openipl-vendor/infinity6c, 53 IPLs and 52 IPL_CUSTs. Base port: ipl-f918a01f / cust-92df7ddd (g53bc6fb).

## Versions and variants
Order of the hardware code, oldest first. Each step only adds: g53bc6fb (= g3024a1a) -> g2472466 -> gfe26698 -> g29c2312 (SDK).

| vendor | our option | kind | what changes |
|---|---|---|---|
| g2472466 | HW_REV=1 | newer fix | DDR values of packages 00 01 0B 0D 31 38, packages 05 09 29 2A 2B 2D, DRAM test-mode sequence for 0B/2B, shorter power-up waits, 1 GiB, trims earlier, BIST retry (below) |
| gfe26698 | HW_REV=2 | newer fix | RTC trim with 20 retries (0034.33-35), arbiter 1650.2D 3F3F, clients woken later for 31 35 38 |
| g29c2312 | HW_REV=3 | newer fix | DRAM test-mode sequence for 01 09 29, halts on variant 1/2 (101F.70[15:14]) |
| MCPMEM=1200/1600/1866 | DDR_RATE= | DDR rate, not CPU | DDR3 synthesizer 1E8F5C / 228F5C / 2E147B; 1200 also slows DDR2. Default DDR3-2133, DDR2-1333 |
| DDR_SPAN_EN=1 | DDR_SPREAD=1 | electrical | 1.5 % spread spectrum on the DRAM clock ("1D5P") |
| CA7_JTAG_EN=0 | CPU_JTAG=0 | electrical | CPU JTAG not put on its pads |
| VOLTAGE=IDAC | CORE_IDAC=1 | electrical | core voltage through the regulator's feedback current, from efuse |
| FBPL=1 | FAST_INIT=1 | loader | shorter waits, 1034.00/01/03, no BIST |
| TTFF, TTFF_NOR (+ MEMAUTOK=0) | FAST_INIT=1 DDR_TRAINING=0 | loader | the same and no DQS training: table values only |
| BOOT=1/2/3 | FAST_BOOT_ESCAPE= | loader | only the IPL_CUST differs; GPIO and ENV IPLs = plain FBPL |
| LZ4COMP=1 | LZ4=1 | loader | IPL_CUST only |
| DUALENV=1 | ENV_DUAL=1 | loader | NOR: only the option string differs, no code uses it. NAND: below |
| NO_ERR_MSG=1 | - | loader | fewer messages |
| NOR, SPI NAND, SD, eMMC | - | storage | **the hardware init is the same** for the same options; only the flash part differs |

IPL_CUST does no SoC init in any version (checked by running it): g29c2312 toggles 0008.3F bit 2 after each DMA, where
g53bc6fb flushes the L3 bridge (1022.05), as shared code does; the SD one sets up its own controller, pads and clock.

BIST retry (g2472466 on, found late: the comparison had never failed the test): BIST fails -> 1012.00 = 0, 8, C, E, F with
500/100/500/500/1000 us -> BIST again -> if it fails, 000E.2E = 0x79 and **the vendor goes on**. We halt there.

## Starting a system without U-Boot (vendor behaviour, all in fastboot.c / jump.S / lz4.c)
- Escape to U-Boot: 1 = LF, CR or 'u' within 20 ms; 2 = pad 103E.51 is input and high; 3 = `ota_upgrade_status` in ENV
  exists and does not start with '0'.
- Linux: partition KERNEL, uImage, run address 0x20008000 if the header has 0. initrd: env `initrd_high` (hex address) and
  `initrd_size` (default 0x600000) from partition `rootfs`. ATAG_CORE + ATAG_CMDLINE (env `bootargs`, leading spaces
  dropped) at 0x20000000, r0 = 0, r1 = 0x572, r2 = 0x20000000, SVC, IRQ and FIQ off, MMU off. No ATAG for the initrd.
- **No device tree is loaded**: the vendor kernel has it built in. Nothing to port; a separate one would need a new format.
- RTOS: partition RTOS, either a uImage or a native image with "RTK_" at 0x20, size at 0x24, run address at 0x2C. The
  native one is loaded with its 0x30-byte header (its first word branches over it). `rtos_base` overrides the address,
  default 0x23408000. ATAGs at run - 0x8000 with `bootargs_rtos`. The RTOS then loads Linux itself.
- LZ4 is uImage compression 5; the vendor unpacks one block only (frame or legacy format), no checksums.
- Not in partition table / bad CRC / does not fit: we print why and go on to U-Boot. The vendor halts or jumps anyway.

Vendor bugs not copied: a uImage RTOS is read 16 bytes short (it uses the 0x30 header size before it knows the type); no
payload CRC check; only the first LZ4 block; "KIMG" appended-ramdisk path whose length variable is only ever 0.

Additions of ours: header and data CRC, signatures (AUTH), ENV of 64 KiB as well as 4 KiB, `${var}` and `\${var}` in the
arguments (one level), OpenIPC's layout (kernel at 0x50000) if the table has no KERNEL. OpenIPC's bootargs need `memlx`,
`memsz` and `mtdparts` saved in the environment: U-Boot works out the first two at run time.

ENV_DUAL: CRC at 0, flag byte at 4, data at 5; the valid copy with the newer flag wins (U-Boot's rule). In the vendor's
NAND build the pointer to the chosen copy is never set, so its only user, `bbm`, does nothing there.

## Described only
- `bbm` (NAND IPL_CUST): env variable `bbm=size,size,...`; moves images inside their partitions around bad blocks after
  factory programming, then removes the variable and rewrites ENV. Writes flash in the loader: left to U-Boot.
- NAND/SD/eMMC stores: other agents. fast_boot() takes any `struct store`.
- USB boot strap (0x1000): the vendor prints a message and halts; so do we.

## usb_updater.bin (ipl-f60d3854, g3024a1a, 36016 bytes)
A complete IPL (hardware init identical to g53bc6fb) for the boot ROM's USB download mode. Instead of flash it runs a USB
device in place of IPL_CUST and starts U-Boot from DRAM without touching flash.
- Controller: MUSB-type at 1425 (index/FIFO registers 1425.x, 1426.x), PHY trims from efuse at 1421. PIO only, polled.
- Descriptors: 1B20:0300, high speed, one configuration, interface 08/06/50 (mass storage, bulk only), EP1 IN and EP2 OUT
  of 512 bytes, "Mass Storage Device", "BigBlue3". INQUIRY says GCREADERUPDATER.
- SCSI: 03, 12, 23, 25 answered; others fail with sense 02/3A. Vendor command **E8**, sub-command in CDB byte 1, length in
  bytes 6-9 (big endian): 1 data to the camera, 4 the last data, 5 the same as 1 without the end mark, 2 read 4 bytes
  of status.
- Protocol: 24 bytes {address, size, MD5}; then a U-Boot uImage to 0x23C00000; MD5 check; signature if fused; compression
  9 (deflate) or 0 to 0x23E00000; status {0D, code, 0, 0}: 0 good, 1 MD5, 4 no uImage or does not unpack; jump. The address
  is stored and printed but not used. After an MD5 mismatch it still jumps to 0x23E00000.
- Not ported: needs the ROM's USB mode and a host tool; our UART loader covers recovery. Whoever does it needs: MUSB
  device, bulk-only transport, E8, MD5. Inflate exists.

## Vendor functions
IPL (addresses of ipl-217101b4, g29c2312; others are the same functions moved):

| functions | role | status |
|---|---|---|
| 329c | main: reset cause, clocks, DDR tables of all packages | done (init.c, soc.c, ddr.c); rates and revisions are options |
| 0728 08dc 0918 0968 09d4 09fc 0a58 0b70 0f08 | DDR PHY, PLL, arbiter, power-up | done (ddr.c) |
| 1340 1484 2b00 2b7c | size, restart, BIST | done (train.c, ddr_restart) |
| 15e8 1a28 | write and read DQS training | done (train.c), DDR_TRAINING |
| 1e24 1f84 1e5c 1eb4 | efuse, analog trims, RTC trim | done (soc.c) |
| 0e10 0e6c | reset cause, CPU clock | done (soc.c) |
| 0714 08c4 14fc | flash clock and pads, chip select | done (flash.c) |
| 2c98 29b4 2260 228c 2328 23d8 | find, read and check IPL_CUST; BDMA | shared code; IPL_CUST itself is part of us |
| 01aa-0456, 0bf4-0c54, 30bc-3278 | AES, SHA, RSA (1122) | shared code, AUTH |
| 12f8 130c 1320 0de0 0d04-0d84 | console, halt, delays, timer | shared code |
| 049a-06f0, 2468-2884, 2bc4 2c1c 5ad0-5e68 | strings, division, memcpy, caches, GIC | shared code or not needed |

IPL_CUST (cust-1965c463; fastboot 6a6c5de4, dual system f856cf24):

| functions | role | status |
|---|---|---|
| 20f4 (1bf0, 2504) | boot source, load, check, unpack, start | shared code; fastboot parts in fastboot.c |
| 0820-090a 131c 155c 32a8 | XZ, inflate, CRC32 | shared code |
| 1f14-20d0, 037e-062a | crypto | shared code, AUTH |
| 0ebc 09fc 1130 1100 | partition table, CIS, BDMA, serial download | shared code |
| 2a24 (6a6c5de4) | kernel, initrd, ATAGs, jump | fastboot.c, jump.S |
| 1a68, 2064 2274.. 1668 (f856cf24) | run address, `rtos_base`, header type, ENV | fastboot.c |
| lz4 (f856cf24) | one-block LZ4 | lz4.c, all blocks |
| ENV1, bbm (58166866, f632ca1c) | second ENV; bad-block moves | ENV_DUAL; bbm not ported |

## Checks
`$P` = python with unicorn 2.1.4, run in the project directory.

    $P tools/compare.py ipl.bin --runs 3 --stress 30
    $P tools/bootcheck.py nor.bin build/infinity6c
    $P tools/infinity6c_builds.py ../openipl-vendor/infinity6c --runs 5
    $P tools/infinity6c_fastboot.py nor.bin ../openipl-vendor/infinity6c

`make` does not rebuild when only CONFIG changes: one OUT per CONFIG.

- infinity6c_builds.py skips writes to byte 2 of 1012.00 (upper half of a 16-bit register) and, for the four TTFF images
  that run into the flash code, that tail. After two failed BISTs it compares up to our halt.
- Unicorn 2.1 carries the IT state over a page end (0xA0001000): four images seemed to lose a 1010.29 write.
- QEMU (ssc377): HW_REV=3 against the g29c2312 chain differs in 0008.3F, 1022.05 (DMA sync, see above), 0016.62 and
  1002.08 (leftovers of the last read).
- lz4.c: 60 streams and 890,000 damaged ones under ASan/UBSan. It found a legacy-format length with bit 31 set that got
  past the bounds check; fixed.

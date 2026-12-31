# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this branch is

`openipc-ingenic` is OpenIPC's U-Boot for Ingenic's XBurst camera SoCs: the
T10, T20, T21, T23, T30 and T31 and their package variants, the XBurst2
T40 and T41, and the A1 NVR SoC (XBurst2). The tree is
**mainline U-Boot v2022.10**, the same release as the other `openipc-*`
branches, plus:

- the OpenIPC boot layer, which is not on this branch: `build.sh` lays
  `shared/` from the `openipc` branch over the tree (`common/openipc.c`,
  `include/openipc.h`, `include/configs/openipc-common.h`,
  `openipc/common.config`, all in `.gitignore`), and Ingenic's parameters
  for it are in `include/configs/ingenic-isvp.h`;
- the T-series support, ported from the vendor U-Boot 2013.07 that
  [OpenIPC/u-boot-ingenic](https://github.com/OpenIPC/u-boot-ingenic)
  carries (Ingenic's ISVP SDK with OpenIPC's changes on top). T23X and
  T23ZN are added from the vendor T23 code and the Ingenic T23 SDK 1.1.0;
- the T40 from [OpenIPC/u-boot-t40](https://github.com/OpenIPC/u-boot-t40)
  (the vendor XBurst2 U-Boot 2013.07, with OpenIPC's "Sync" commit);
- the T41 from the Ingenic T41 SDK 1.2.0 (20230713) U-Boot, which no
  OpenIPC repository carried;
- the A1 from the Ingenic A1 SDK 1.7.0 U-Boot.

The whole boot chain is built here from source, the vendor SPL included;
there is no binary blob (u-boot-ingenic shipped one for the T31LC: it is
the standard T31 SPL with the T31LC clocks, which this tree builds).

CI and user docs live on the `openipc` branch:

- `.github/workflows/ci.yml` only calls `build-ingenic.yml@openipc`.
- `git show origin/openipc:CLAUDE.md` covers the workflow invariants.
- `git show origin/openipc:shared/README.md` covers the OpenIPC layer: its
  two rules, the default environment, what a family's branch keeps. A
  change to it is made there, once, for every family.

Adding or dropping a target needs both branches: here `build.sh`
(`ALL_SOCS`) and `openipc/<soc>_config`; there `build-ingenic.yml`'s matrix
and the README.

## Targets

| Target | Kconfig | CPU / DDR clock | DDR |
| --- | --- | --- | --- |
| t10, t10l | T10 (+LITE_VERSION) | 860 / 400, 712 / 400 MHz | DDR2 64 MiB, DWC PHY |
| t20, t20l, t20x | T20 (+LITE_VERSION, +DDR2_128M) | 860 or 712 / 500 MHz | DDR2 64/128 MiB, DWC PHY |
| t21n | T21 | 864 / 450 MHz | DDR2 64 MiB, internal Ethernet PHY |
| t23n, t23zn, t23x | T23 + T23N / T23ZN / T23X | 1188 / 600 MHz | DDR2 64/128 MiB |
| t30n, t30l, t30x, t30a, t30a1 | T30 (+LITE, +DDR2_128M, +T30A, +DDR3_128M) | 900 / 500, 750 / 500, T30A 1200 / 600 MHz | DDR2/DDR3 64/128 MiB |
| t31n, t31l, t31x, t31a, t31al, t31lc | T31 (+LITE, +DDR2_128M, +DDR3_128M+T31A, +T31AL, +T31LC) | 1404 / 500, 1008 / 500, 1392 / 600, T31A 1392 / 750, T31LC 1104 / 500 MHz | DDR2/DDR3 64/128 MiB |
| t40n, t40xp, t40a | T40 + T40N / T40XP / T40A (XBurst2) | 912 / 550, 1008 / 700, 1008 / 700 MHz | DDR2 128 MiB, DDR3 256 MiB, DDR3 1 GiB |
| t41l, t41lq, t41n, t41nq, t41a, t41zx, t41xq | T41 + T41L / T41LQ / T41N / T41NQ / T41A / T41ZX / T41XQ (XBurst2) | 1104 / 600 (L, LQ), 1104 / 750 (N), 1104 / 700 (NQ, ZX, XQ), 1300 / 800 (A) MHz | DDR2 64 MiB (L, LQ), DDR3 W631GU6NG 128 MiB (N, NQ, A), W632GU6NG 256 MiB (ZX, XQ) |
| a1 | A1 (XBurst2) | A1N, A1L 1104 / 804, A1NT, A1X 1104 / 700, A1A 1200 / 804 MHz | DDR3: A1L 128, A1N and A1NT 256, A1X 512 MiB, A1A 2 GiB; one image, picked by eFuse |

The names are u-boot-ingenic's (`u-boot-<target>-nor.bin` in
OpenIPC/firmware `latest`), and each target selects what its boards.cfg
line selected there. u-boot-t40 published its T40 images as
`u-boot-<target>-universal.bin`; here they are `-nor.bin` like the rest,
and the T40s and the A1 have SPI NAND images too, `u-boot-<target>-nand.bin` (from
u-boot-t40's isvp_t40*_sfcnand; see "T40 SPI NAND"). The clocks and the DDR chip follow from the Kconfig
options in `arch/mips/mach-ingenic/include/mach/<soc>-hw.h`, the vendor
header's hardware section.

Each `openipc/<target>_config` sets `PRODUCT_SOC` to the family (`t31`)
and `PRODUCT_SOCMODEL` to the target (`t31n`). The environment's `soc` is
the family, as u-boot-ingenic's was: OpenIPC firmware is published per
family (`uImage.t31`, `rootfs.squashfs.t31`, `firmware.bin.t31`), which
`uk`, `ur`, `urfile` and the recovery fetch, and the T30's `load_ingenic`
builds `tx-isp-${soc}` from it. Only `ubfile` (`u-boot-t31n-nor.bin`) and
the `Board:` line use the target, also in `socmodel`.

`tftp` is an alias of `tftpboot`, the name u-boot-ingenic had; the shared
`common/openipc.c` defines it on every family. Autoboot stops on Ctrl-C only (the shared `common.config`), on
every target; u-boot-ingenic's XBurst1 builds stopped on Enter.

## Relationship to mainline

```sh
git diff --stat v2022.10 HEAD
git diff --diff-filter=M v2022.10 HEAD         # the mainline files we patched
```

**Added**

| Area | Location |
| --- | --- |
| SoC: SPL, PLL, clocks, DDR, timer, reset, caches, GPIO, UART | `arch/mips/mach-ingenic/` (`ARCH_INGENIC`; `<soc>/` per SoC; `xburst2/` the T40's CPU, G-OST timer, GPIO, SFC and DDR code), headers `arch/mips/include/asm/arch-<soc>/` (vendor), `include/mach/` |
| DDR register values, computed on the build host | `arch/mips/mach-ingenic/ddr_params_creator.c`, `ddr2_params.c`, `ddr3_params.c` (vendor `tools/ingenic-tools`; XBurst2's in `xburst2/`), chip timings `xburst{,2}/include/ddr/` (the vendor changed them between the generations) |
| Board: pins, clock parents, quirks of OpenIPC cameras | `board/ingenic/isvp/isvp.c` |
| SPI NOR on the SFC, non-DM | `drivers/mtd/spi/jz_sfc_nor.c` (`JZ_SFC_NOR`), providing `spi_flash_probe()`; clears block protection at probe (`sfc_unlock()`), reads (plain READ) at `OPENIPC_FLASH_READ_HZ` capped at 33 MHz, everything else at `OPENIPC_FLASH_WRITE_HZ` |
| SD card on MSC0, non-DM | `drivers/mmc/jz_mmc_legacy.c` (`JZ_MMC`); the T40's SDHCI: `drivers/mmc/jz_sdhci.c` (`JZ_SDHCI`, on mainline's SDHCI core) |
| Ethernet (Synopsys GMAC), non-DM | `drivers/net/jz_gmac.c`, `synop_gmac.c` (`JZ_GMAC`) |
| Memory map, the OpenIPC layer's parameters | `include/configs/ingenic-isvp.h`, ending in `#include "openipc-common.h"` |
| OpenIPC boot layer | laid over the tree by `build.sh` from `shared/` on the `openipc` branch; `last_stage_init()` calls its `openipc_helper()`, after the network |
| Kconfig fragments, the image packer, the build | `openipc/`, `build.sh` |

**Patched mainline files**: `arch/mips/{Kconfig,Makefile}` (the hook, cache
sizes), `arch/mips/include/asm/global_data.h` (`gd->arch.gi`, the SPL's
clock record), `arch/mips/include/asm/gpio.h` (the vendor GPIO API),
`common/Makefile` (the layer stays out of the SPL), the `JZ_*` driver
hooks in `drivers/*/{Kconfig,Makefile}`, `cmd/Kconfig` (`CMD_SF`),
`env/Kconfig` (`ENV_IS_IN_SPI_FLASH`), `net/eth_legacy.c` (`eth_init()` is
not entered again while it runs: `jz_init()` prints, and with the network
console on, each line would start the GMAC again under it).

The vendor's hardware constants keep their vendor names (`CONFIG_SYS_APLL_FREQ`,
`CONFIG_DDR_CS0`, ...) in the mach headers, outside `include/config.h`, so
the ported code reads as the vendor's; what selects them is Kconfig.

## Boot

1. The boot ROM reads the SFC boot header at flash offset 0 (three words,
   then 2 KiB the ROM keeps; it checks a CRC7 of the SPL from 2 KiB on at
   byte 9 and the SPL length at byte 12), copies the SPL into the cache,
   locked as RAM at 0x80001000, and runs it on its own stack.
2. The SPL (`arch/mips/mach-ingenic/start.S`, `spl.c`) runs the vendor
   sequence: pin functions, UART1 clock and console, OST timer, clocks
   stopped, PLLs, clock gates and parents, DDR (`ddr_innophy.c` on the
   T21/T23/T30/T31, `ddr_dwc.c` on the T10/T20, the DQS training where the
   vendor builds it). Its limit is the vendor's 26 KiB slot.
3. It reads the uImage at 0x6800, lzop-packed U-Boot, into DDR at
   0x80200000, unpacks it to 0x80100000 and jumps there. U-Boot then
   relocates itself to the top of the DDR.

`openipc/ingenic-image.py` writes the CRC7 and the length, pads the SPL to
0x6800 and appends the uImage; the image ends before the environment at
0x40000. One file, written at offset 0 by a programmer or by `run ub`.

### T40 (XBurst2)

The same image layout and SPL flow, with what u-boot-t40's SPL adds:

- `start.S`: Cause.IV set by read-modify-write; no BTB or $12.2 writes.
- First thing in `board_init_f()`: TCU timer 3 started (the vendor's
  boot-time stamps); then the CCU IFU loop closed (0xb2200fe0 |= 0x18).
- DDR: `xburst2/ddr_innophy.c` with the hardware training the vendor
  header selects (no DQS software training).
- Before the jump: L1 and L2 written back (`flush_cache_all()`), then the
  L2 size set (0xb2200060 = 0x400, 128 KiB) between sync + uncached loads.
- The SPL is padded with 0xff to 64 bytes (`spl_pad_to_block`) and, on
  t40n/t40xp (SPL_PARAMS_FIXER in their boards.cfg lines, not t40a), gets
  the boot ROM's parameter block at 256 (`spl_params_fixer`: "INGE", the
  length rounded to 512, CPM descriptors for APLL/MPLL/CPCCR/SFC); both in
  `openipc/ingenic-image.py`, equal to the vendor's but for the length.
- Caches: `xburst2/cpu.c`, the vendor's `asm/jz_cache.h` loops; range
  operations on L1 only, as the vendor did.
- U-Boot keeps to the first 256 MiB (KSEG0), as the vendor's
  CONFIG_SYS_SDRAM_MAX_TOP did: the T40A has 1 GiB.
- The vendor's clock id `SFC` is `SFC_CLK` here: `SFC` was the MTD id's
  macro in the branch's own openipc-common.h, before the shared layer.

### T41 (XBurst2)

The T40's flow, with what the T41 SDK's SPL changes (`arch/mips/cpu/xburst2/t41`):

- `start.S`: the RISC-V core forced into soft reset (0xb2200fe0 bit 31)
  first; after Cause, the SDK's GPIO A/B/C writes (PA06-PA19, PA15,
  PB00-PB31, PC00-PC31 at 0xb001x134/144/138/148/1a4).
- The CCU IFU loop closed with 0x78 (the T40: 0x18).
- Pins: the SDK's GPIO layer (`t41/gpio.c`, the SDK's jz_gpio_common.c
  with `t41/gpio_func.c`): drive strengths from its table (MSC0 4 mA),
  PB00-PB03/PB05 pulled up, pulls by `gpio_set_pull()`.
- The banner names the chip from the eFuse ID at 0xb3540250 (T41N, L, ZL,
  ZN, ZX, A, LQ, NQ; there are no SDK configurations for the ZL and ZN).
- DDR: the SDK's second DDR generation in `t41/ddr/` (its own
  `ddr_innophy.c`, `ddr_params_creator` of `ddr_creator_chip`, and the
  headers in `t41/include`, ahead of the XBurst2 ones on the include
  path); `sdram_init(pll_sel)` again with the next PLL selection while an
  uncached pass over the DDR fails (it resets past the second), then
  `epc_debug()` (`t41/epc_debug.c`: both cores' reset PCs, core 1 woken on
  an ORAM stub; the vendor asm's operands fixed) and a cache pass that
  resets when it fails (`t41/ddr_check.c`).
- SFC: the flash on SFC0 (SFC1 left out, its pins and clock set as the
  SDK's SFC0_NOR+SFC1_NOR targets set them); the SPL reads the flash's
  address length from the boot header (`sfc_nor_addrlen()`); 4 KiB erases
  (CONFIG_SFC_MIN_ALIGN 0x1000, the SDK's); the SDK's chip table, the
  T40's plus XT25Q128D and NM25Q64EVD.
- L2 size set by read-modify-write of bits 12:10.
- GMAC: the MAC PHY clock 50 MHz on a T41N/T41L (or unmarked) chip without
  eFuse 0x2c bit 15, else 25 MHz; the PHY (LAN8720 on the SDK board) reset
  on PB28; link, speed and duplex by the SDK's PHY table (OUI).
- The kernels' MTD id is `sfc0_nor`. The `_lp` SDK builds (lower clocks)
  are a clock profile of the same chips and are not built.

### A1 (XBurst2)

One image, `u-boot-a1-nor.bin`, for every package. The SDK builds one per
package, or an `A1ALL` for four of them; this is `A1ALL` with the A1A added.

- `a1/Makefile` builds the SDK's `ddr_params_creator` once per package and
  `a1/params.c` holds the five results (clocks, DDRC and PHY values).
  `a1_params_init()` points `pddr_params` at the one the eFuse names
  (0xb3540250 >> 16: 1111 A1N, 2222 A1X, 3333 A1L, 4444 A1A, 5555 A1NT), in
  the SPL, before relocation and again after it. An unknown code stops the SPL.
- The A1A's write levelling, `#ifdef CONFIG_A1A` in the SDK, is a check of
  the code in `a1/ddr/ddr_innophy.c`.
- The SPL slot is the SDK's 34 KiB (0x8800, `ingenic-image.py --slot`).
- Pins and GPIO are the T40's code (`xburst2/gpio.c`) with `a1/gpio_func.c`;
  the flash is on SFC0 as on the T41, MTD id `jz_sfc`.
- Ethernet is GMAC0 only, a DWC XGMAC (`drivers/net/a1_xgmac.c`): RMII, a
  25 MHz PHY clock, PHY reset on PC18, which is the SDK's default board and
  the A1N NVRs seen. GMAC1's reset pin differs between boards.
- Boot logo on HDMI and VGA, the command and environment of the other NVR
  SoCs: `bootlogo` (`cmd/a1_bootlogo.c`), run by `preboot` through
  `showlogo`, `$dispmode` picks the mode. `drivers/video/ingenic/a1_disp.c`
  starts the VDE's GUI layer, U-Boot's DesignWare HDMI core, the PHY and the
  VGA DAC at a fixed mode, sets the VPLL to it, and turns all of it off
  before Linux. A picture is a BMP. `a1_logo_paths.h` is generated by
  `openipc/tools/logo/gen-logo.py`.
- `osmem` / `rmem` default to the A1N NVR's 190M / 66M; `a1_memory_env()`
  gives the A1L, A1X and A1A theirs while both are at the default.
- `u-boot-a1-nand.bin` is the SPI NAND image, again one for every package:
  the T40's (below) on SFC0, with the A1 SDK's 50 MHz, 27 KiB slot and x1
  reads (`CONFIG_SPI_STANDARD`). The SPL has some 700 bytes left there with
  the five DDR tables.

### T40 SPI NAND

`build.sh t40n` (and t40xp, t40a, a1) builds a second image with
`openipc/nand_config` after the target's fragments, as openipc-hisilicon
builds its NAND images; `NAND_SOCS` in build.sh names the targets.

- SPL: the boot header's third word is SFC_NAND's (pages per block / 32
  and bytes per page / 1024: 0x02020000 for 2048+64-byte pages, 64 per
  block), the slot is the vendor's 27 KiB (0x6c00, `SPL_MAX_SIZE`), the
  0xff padding up to it the vendor's; no params block (no SPL_PARAMS_FIXER
  on these lines). `xburst2/spl_sfc_nand.c` is the vendor's
  common/spl/spl_sfc_nand.c: the SFC at 50 MHz with the DEV_CONF timing
  `sfc_timing_params` computes, the chip probed by ID (sample delay moved on
  after every miss, up to 10), write protection off, QE|ECC|BUF on, pages
  read through the cache, the ECC status read, a block skipped when its
  first page's spare starts with anything but 0xff. The chip table
  (`sfc_nand_params.h`) and the timing are made on the build host from
  the vendor's tools/ingenic-tools/nand_device, both byte-identical to the
  vendor build's.
- The SPL has the shared table without names, spare and block counts:
  `spl_spinand_ids`, a host program, writes `spl_spinand_ids.h` from it.
- A part in neither chip list (SPL `sfc_nand_params.h`, U-Boot `chips/`)
  is looked up in the shared layer's `include/openipc-spinand.h` (ID after
  the dummy byte, then without), else read from its ONFI parameter page
  (OTP page 1); the SPL tries that after the sample-delay sweep. Such a
  part reads single-line with the entry's ECC status field (an
  uncorrectable page still stops the SPL), its 3-byte cache-read address
  and plane select. QE is set only when `CONFIG_SPI_STANDARD` is not.
- `SFC_NOR` is off on these, as in the vendor's NAND builds: clk_init()
  leaves the SFC clock gate as the boot ROM set it.
- U-Boot: `drivers/mtd/nand/raw/jz_sfc_nand/` (`JZ_SFC_NAND`), the vendor's
  jz_sfc_v1 NAND driver, its transfer layer (`jz_sfc_common.c`) and chip
  drivers, registered as nand0 from `board_nand_init()`
  (SYS_NAND_SELF_INIT) with its own mtd operations, so nand, mtdparts and
  ubi work; the partitions from mtdparts, not the vendor's burner table.
- Layout and environment: openipc-hisilicon's, `768k(boot),256k(env),-(ubi)`
  on `sfc_nand` (the vendor kernels' ingenic_sfc_v1/v2 NAND MTD name), the
  kernel in the UBIFS rootfs, the environment at 0xc0000 (256 KiB,
  ENV_RANGE too), `urfile=rootfs.ubifs.<soc>`; the image must end before
  0xc0000. common/openipc.c's NAND paths are on for `JZ_SFC_NAND`
  (`OPENIPC_SPI_NAND`, the FMC's or the SFC's).

## Hand-off to the kernel

Mainline MIPS `bootm` (argc/argv/envp in a0-a2), as the vendor U-Boot did.
The kernel's command line from the environment: `mem=${osmem}
rmem=${rmem} console=ttyS1,115200 ... mtdparts=jz_sfc:...`, the MTD name
of the vendor kernels. `osmem`/`rmem` default to 40M and 24M@0x2800000
(64 MiB packages) or 64M and 64M@0x4000000 (128 MiB), as u-boot-ingenic;
on the T40 as u-boot-t40 set them: T40N 48M, 64M@0x3000000 and
`nmem=16M@0x7000000`, T40XP 100M, 128M@0x6400000 and `nmem=28M@0xE400000`,
T40A the 64 MiB defaults (u-boot-t40 left it there). `nmem` is in the
environment only, not in bootargs, as there. On the T41 as the SDK's
bootargs: L/LQ 32M and 32M@0x2000000; N/NQ 48M, 64M@0x3000000,
`nmem=16M@0x7000000`; ZX/XQ 100M, 128M@0x6400000, `nmem=28M@0xE400000`;
the T41A as the N (the SDK gives it the 256 MiB split, past its 128 MiB).
The T41's `mtdparts=` name `sfc0_nor`.

The top 36 KiB of `${rmem}` are kept (isvp.c): 32 KiB for the kernel's
ramoops, then the boot counter's page. At bootm, `board_fixup_cmdline()`
(a weak hook in `bootm_process_cmdline_env()`) gives the kernel
`rmem=<size-36K>K@<base>` and appends `bootcount=0x<addr>
ramoops.mem_address=0x<addr> ramoops.mem_size=0x8000`, as
openipc-sigmastar's bcargs. The environment is never changed. Only the
vendor libimp reads `rmem=`: sscanf `%dM@%x`/`%dK@%x`, or T40's memparse;
the base must be page-aligned. U-Boot relocates under the default rmem's
kept block (`board_get_usable_ram_top()`, which also holds the 256 MiB
KSEG0 clip). A saved rmem whose block is under U-Boot gets no counter.
If the kernel's `rmem=` doesn't end at the block, the counter is zeroed.
The T41 SPL's DDR check (`t41/ddr_check.c`) puts back each word it tests:
otherwise every 260th byte of the first 64 or 128 MiB is 0x5a5a5a5a after
a reset.

## Board quirks kept from u-boot-ingenic

- T31 (not T31A/T31AL): PA25/PA26, the flash's IO2/IO3, inputs without
  pulls in `board_early_init_f()`.
- T23: the vendor SPL's GPIO A/B drive strengths (`start.S`), UART1 pull-ups,
  PB06 pull-down, MSC0 pins driven low (`board_early_init_f()`).
- T23/T31: PB24 (UART1 RX) pull-up; T31: GPIO62 low (HiChip SD power).
- No Ethernet PHY found (`jz_net_initialize()` < 0): T31 GPIO61 (PPS) and
  GPIO48 (Wyze V3) low, T20 the Wyze V2 USB/SD power and card-detect
  pulse; on T10-T31 `extras=nogmac` for the kernel unless set, and no
  network device is registered, so network commands fail at once (the
  GMAC's DMA reset needs the PHY's clock; `synopGMAC_reset()` gives up
  after a second instead of hanging). T40/T41 are left out: the vendor
  U-Boot found their PHY only in `jz_init()`. When the PHY does
  answer, the `nogmac` this code set (marked `nogmac_auto=1`) is dropped:
  the first boot saves its environment, so one missed probe otherwise
  disabled the GMAC for good (OpenIPC/firmware#1885). An unmarked
  `extras=nogmac` is the owner's (builder's Wi-Fi-only profiles) and
  stays. The SD recovery therefore runs from `last_stage_init()`, after
  the network. The T20 repeats the PHY search for up to 500 ms before it
  counts as missing, with MDC at the divider `jz_init()` sets.
- T40: GPIO port A PA00-PA22 at 1.8 V (`board_early_init_f()`); the
  GMAC as u-boot-t40 drives it (L2 written back around DMA buffers, MDC
  divider /2, CPM PHY control set in `jz_init()` with bit 23 cleared for
  an external PHY, a shorter IP101G reset on GPIO PC7), keeping OpenIPC's
  PHY id return. No nogmac quirk: u-boot-t40 had none.
- The first boot with a blank environment saves the default one
  (`openipc_helper()`), as u-boot-ingenic's env_common.c did.

What u-boot-ingenic did with its own commands (`sdupdate` with
`autoupdate-*.img`, `boot.scr` on every boot, rootfs size detection in
`sf probe`) is the OpenIPC layer's SD recovery and firmware scan here.

## Build

```sh
bash build.sh            # every target
bash build.sh t31n       # one
```

Toolchain `mipsel-linux-gnu-` (Debian/Ubuntu `gcc-mipsel-linux-gnu`), plus
`lzop`, `python3` and `git` (the shared layer is fetched from the
`openipc` branch; `OPENIPC_SHARED_REF` names another revision,
`OPENIPC_SHARED` a local checkout's `shared/`). `.config` is
`openipc/openipc_config`, the target's fragment (and `nand_config`), then
the shared `openipc/common.config`. Images land in `output/` as `u-boot-<target>-nor.bin`,
and `u-boot-<target>-nand.bin` for the T40s.

## How it was verified

CI builds only. qemu-bench (`qemu-system-mipsel`, machines `t10` to `t41`,
`docs/ingenic.md` there) boots these images from a NOR or SPI NAND file.
On the shared layer: t20, t31n, t40n and t41n install OpenIPC's release
from an empty flash over TFTP and boot it to the login; a t31n environment
saved by the earlier build gets the retired commands replaced and keeps the
rest; past the boot limit the network console broadcasts, both recovery
scripts are looked for, a served one runs, and else the failsafe boots;
t40n's NAND image installs a UBIFS rootfs and boots its /boot/uImage.

Against the vendor tree (u-boot-ingenic, T20/T21 from 90873ad, before its
T23 commit broke them; u-boot-t40 for the T40; the T41 SDK for the T41)
built for every target:

- the generated `ddr_reg_values.h` is byte-identical;
- 76 hardware macros the ported code uses evaluate to the same values
  (preprocessor dump of the vendor `include/config.h` against Kconfig +
  `mach/ingenic.h`); this caught the GPIO port stride, 0x100 on the
  T10/T20 and 0x1000 on the others;
- the SPL header CRC7/length match the vendor `spi_checksum`; on the T40
  94 macros (L1/L2 cache, PLLs, CPCCR, DDR, GMAC, SFC; PHY_TYPE_IP101G
  undefined on both sides, as in isvp_t40.h) and the first 512 bytes of
  the SPL (header, params block) match, but for the length fields;
- adding the T40 left the XBurst objects byte-identical (code and data,
  debug info stripped; only the SPL's build time differs);
- on the T41 116 macros match (caches, PLLs, CPCCR, DDR and its options,
  GMAC, SFC0/SFC1, MSC), the first 2 KiB of the SPL match but for the CRC
  and length bytes, and the CRC7 of the vendor SPLs is reproduced; adding
  the T41 left the XBurst and T40 images byte-identical but for the build
  time.

- the T40 NAND images: the DDR tables, the SPL's chip table and SFC
  timing byte-identical, 100 macros equal (the 94 plus SFC_NAND/SFC_NOR,
  the NAND rate, page and block size, SPI_STANDARD, SPL_MAX_SIZE), the first
  2 KiB of the SPL equal but for the CRC and length bytes; adding them
  left all 30 NOR images byte-identical (built with one SOURCE_DATE_EPOCH).

None of it has run on a camera yet.

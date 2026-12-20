# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this branch is

`openipc-hisilicon` is OpenIPC's U-Boot for 44 HiSilicon and Goke IP-camera
and NVR SoCs. It is **mainline U-Boot v2022.10** with HiSilicon/XMedia vendor SDK code
grafted on, plus OpenIPC's own boot layer. CI and user-facing docs live on the
`openipc` branch:

- `.github/workflows/ci.yml` here only calls `build-hisilicon.yml@openipc`.
- The `openipc` branch has its own `CLAUDE.md` on the workflow invariants. Read
  it with `git show origin/openipc:CLAUDE.md`.
- Adding, removing or holding a SoC needs a change on **both** branches.
  - Here: `build.sh` (`build_soc`, `ALL_SOCS`) and `openipc/<soc>_*`.
  - There: both workflow matrices and the README.

## Relationship to mainline

```sh
git diff --stat v2022.10 HEAD                     # whole delta (~2500 files, ~530k lines)
git diff --diff-filter=M --stat v2022.10 HEAD     # the ~60 mainline files we patched
git log --oneline v2022.10..HEAD                  # our history
```

History on top of `v2022.10`:

- **`1ba97e9c9e4` "OpenIPC HiSilicon baseline"**: one squashed commit that
  imports all the vendor code.
- After it come ~40 OpenIPC commits:
  - SoC family ports (cv200, cv300, 18ev100, 16av100, 3536, 3520d, 3521a, 3531a, 3519v101,
    xmorca);
  - the recovery and env work;
  - flash IDs ported from u-boot-xmedia;
  - fixes.
- `origin/main` (equal to `master`) tracks mainline. Its merge-base with this
  branch is exactly `v2022.10`, so a mainline rebase means moving the
  baseline commit forward.

### Where the vendor code lives

Most of the delta is **added files**: whole vendor subsystems in new
directories. Mainline U-Boot has no counterpart for them.

| Area | Location |
| --- | --- |
| Per-SoC first stage: `start.S`, lowlevel init, DDR/PLL init, `hw_compressed/` (the decompressing loader that becomes `u-boot-z.bin`) | `arch/arm/cpu/armv7/{hi35xx,xm7xxx,xmorca}/`, and for the ARM926 parts `arch/arm/cpu/arm926ejs/{hi3516cv300,hi3518ev100,hi3518ev200}/` |
| Machine glue | `arch/arm/mach-hi35xx`, `arch/arm/mach-xmedia`, `arch/arm/mach-vendor` |
| Targets | `arch/arm/Kconfig`: `TARGET_HI*`/`TARGET_XM*` and the `*_FAMILY` symbols, `ARCH_BSP` |
| Boards | `board/hisilicon/<board>/`, `board/xmedia/<board>/`. Goke parts are XMedia dies, e.g. `xm72050200` = gk7205v200; `xmorca` = GK7206V1 |
| Per-SoC headers | `include/configs/<board>.h` |
| DDR training | `drivers/ddr/{hisilicon,xmedia,vendor}` (`vendor/` is the newer-SDK one, used by `ARCH_BSP`) |
| SPI flash (FMC, plus HISFC350 on old parts) | `drivers/mtd/fmc_*.c`, `drivers/mtd/spi/{fmc100,hisfc350}`, `drivers/mtd/spi/vendor_spi_nor.c`, `include/fmc_common.h`, `fmc_spi_ids.h` |
| NAND: SPI-NAND through FMC, HISNFC100 SPI-NAND on Hi3516AV100/DV100, and the HINFC301 parallel controller on V1 parts | `drivers/mtd/nand/raw/{fmc100,hisnfc100,hinfc301}`, `nfc_common.c` |
| Ethernet MACs | `drivers/net/{hisfv300,sfv300,femac,higmacv300,gmacv300,ftgmac030,histmmac}` (`histmmac`: the Hi3536 V100's Synopsys GMAC + TNK) |
| MMC/SDHCI | `drivers/mmc/{himci*,bsp_*,xm7*}.c` |
| USB | `drivers/phy/{hibvt,xmedia}`, `drivers/usb/gadget/udc3` |
| HW gunzip | `lib/hw_dec`, plus `cmd/hwzimage.c` and `cmd/cmd_ugzip.c` |
| ATAGs and I2C helpers | `drivers/lhs` |
| GPIO and pad-mux (`gpio status` shows the live pad function) | `drivers/gpio/hi_*` |
| Newer-SDK (`ARCH_BSP`: cv610/cv608, hi3519dv500) extras: OSD, audio, OTP, verified boot, security subsystem | `product/`, pulled in by `Makefile-otproduct`; `securec/` (Huawei bounds-checked libc) |
| Signed boot-image packers (GSL + DDR table + U-Boot), one per SDK generation | `image_tool/` (cv610/cv608, prebuilt `input/gsl.bin`), `image_tool_hi3519dv500/` |
| GSL first-stage sources. `gsl/` (cv6xx) is **not built**: those images use the prebuilt `image_tool/input/gsl.bin`. `gsl_hi3519dv500/` is built into `image_tool_hi3519dv500/input/gsl.bin` | `gsl/`, `gsl_hi3519dv500/` |
| Vendored host tools | `extras/gzip-1.11` (built by `build.sh`) |
| Boot logo on HDMI/VGA, NVR SoCs (`HI_VO`, see "Boot logo" below) | `drivers/video/hisilicon/` (vendor VO per die, `hdmi/` = trimmed hdmi_v2, `jpegd/`), `cmd/hi_bootlogo.c`, `include/hi_disp.h` |
| OpenIPC's own per-SoC inputs | `openipc/`: config fragments and reginfo; `reginfo/` holds the cv6xx and hi3519dv500 DDR tables |

### Mainline files we patched

The patched files are listed by `git diff --diff-filter=M v2022.10`. These
changes conflict on a rebase and change mainline behaviour:

- **Build system**:
  - The top-level `Makefile` adds the `u-boot-z.bin` / `u-boot-z.clean`
    targets. They run the per-SoC `hw_compressed/` Makefile on `u-boot.bin`
    and the `.reg` table. `u-boot-z.bin` is the flashable image; `u-boot.bin`
    alone does not boot.
  - It also adds `ddr_training_prepare`/`_clean`, chained into `prepare` and
    `clean`. These build the DDR training `cmd_bin` per family.
  - It adds `securec/` and `drivers/ddr/...` to `libs-y`.
  - `config.mk` exports `VENDER_CHIP`.
  - The various `Kconfig`/`Makefile` files only hook in the new directories.
- **Reverted-to-vendor copies.** The SDK carried older U-Boot copies of some
  mainline files, and the baseline commit took those copies over mainline's.
  The diff of these files shows mainline features *removed*. That is
  intentional and not a regression to "fix" piecemeal.
  - `drivers/mtd/spi/spi-nor-core.c`, `spi-nor-ids.c` and
    `include/linux/mtd/spi-nor.h`: SCCR/octal-DTR is gone and
    `stm_is_unlocked` became `stm_is_locked`.
  - `cmd/sf.c`: the `flash_is_unlocked` write/erase guard is dropped.
  - `drivers/usb/host/xhci*.c` and `include/usb/xhci.h`: the vendor xHCI,
    which includes the hibvt/xmedia PHY headers.
- **Small hooks**:
  - `serial_pl01x.c` adds `serial_enable_output()`, used for `silent=1`.
  - `nand_base.c`, `mtd.h`, `rawnand.h` and `spi_flash.h` gain the vendor
    fields and IDs.
  - `cmd/gpio.c` gets the legacy `gpio status`.
  - `cmd/net.c` (its `tftp` alias is the shared layer's now), `mmc_boot.c`,
    `vsprintf.c`, `include/common.h`,
    `arch/arm/lib/reset.c` and `mach-types.h` carry small vendor hooks.
  - `env/Kconfig` lets `ENV_IS_IN_SPI_FLASH` depend on `FMC ||
    HISFC350_SPI_NOR`, not on DM SPI.
  - `scripts/check-config.sh` no longer fails on ad-hoc `CONFIG_`s, because
    the vendor headers define many.
- **Deleted**: mainline's CI configs (`.azure-pipelines.yml`,
  `.gitlab-ci.yml`), `.checkpatch.conf`, `.mailmap`, and a few binary test
  fixtures.

### The vendor driver model

Most SoCs bypass mainline's DM SPI/MTD stack:

- **SPI flash** goes through the vendor FMC driver straight into
  `spi_flash`. `fmc_common.c`/`fmc100` serve every FMC SoC. One
  `drivers/mtd/fmc_<soc>.c` per SoC supplies clocks and IO; register-layout
  differences are `#ifdef CONFIG_TARGET_<SOC>` blocks in `fmc_common.h`.
- **HISFC350** (`drivers/mtd/spi/hisfc350`, the V1 parts: hi3518ev100/
  cv100/av100, hi3516cv100/av100/dv100, hi3520d family, hi3535, hi3536v100)
  takes the shared layer's flash settings (`OPENIPC_FLASH_*`):
  - reads STD or FAST (0x0B), dual output only with `OPENIPC_FLASH_WIDTH`
    2, writes STD only;
  - each op gets the fastest controller step at or under its cap (read
    `OPENIPC_FLASH_READ_HZ`, 33 MHz for plain READ; program and erase
    `OPENIPC_FLASH_WRITE_HZ`). The 12/56 MHz SoCs (hi3518, hi3516cv100)
    keep FAST READ at 56 MHz rather than drop to 12;
  - a part not in the table (`hisfc350_generic_info()`) is sized by its
    capacity byte, 1-32 MiB, else refused; no SFDP;
  - `hisfc350_unlock()` clears BP/TB/SEC/CMP/SRP (WPS and Macronix WPSEL
    by 0x98) on every probe and says so if a bit survives.
- **FMC SPI NAND** (`drivers/mtd/nand/raw/fmc100`) reads STD or FAST
  (dual only with `OPENIPC_FLASH_WIDTH` 2), writes STD, clocks capped at
  `OPENIPC_FLASH_READ_HZ`/`_WRITE_HZ`. A part not in
  `fmc_spi_nand_ids.c` is taken from the shared layer's
  `include/openipc-spinand.h` (geometry only: the FMC does the ECC), three
  ID bytes (what the FMC reads); else from its ONFI parameter page (OTP
  page 1, read in register mode with the chip's ECC off); else refused.
  Either way 2 or 4 KiB pages, a 128 or 256 KiB block, a spare area of at least
  1/32 of the page and a power-of-two block count; a two-plane part is
  not taken, the driver has no plane select (the table's own two-plane
  entries are as the vendor listed them).
- **HISNFC100 SPI NAND** (`drivers/mtd/nand/raw/hisnfc100`, Hi3516AV100/
  DV100, registers at 0x10040000, buffer at 0x54000000) is the vendor
  2010.06 driver behind a `cmdfunc`, as fmc100 is. Page size and ECC come
  from the board's straps in CFG (the vendor's HARDWARE mode), because the
  boot ROM reads U-Boot with them. Reads, writes, clock caps and the
  shared-table fallback follow FMC SPI NAND (no ONFI fallback there).
- **The Ethernet MACs** are legacy non-DM drivers.
- **Kernels are booted with ATAGs**, not a DTB (`CONFIG_SUPPORT_PASSING_ATAGS`
  in `openipc-hisilicon.h`).

When a new die differs from a supported one, extend the tree's driver with
`#ifdef CONFIG_TARGET_<SOC>`. Do not import the SDK's duplicate copy. The
GK7206 port (`784ae4105ee`) is the worked example for FMC, hw_dec and
timestamp.

## Build

```sh
bash build.sh               # every SoC in ALL_SOCS; continues past failures, exits non-zero if any failed
bash build.sh hi3516cv300   # one or more SoCs (CROSS_COMPILE defaults to arm-linux-gnueabi-)
```

Output:

- Images land in `output/`: `u-boot-<soc>-{nor,nand}.bin`, or
  `u-boot-<soc>[-<model>]-{nor,nand}.bin` for the SoCs in `BOOTIMG_TABLE`
  (cv608, cv610, hi3519dv500), one per board. hi3519dv500 is arm64 and builds with
  `CROSS_COMPILE64` (default `aarch64-linux-gnu-`).
- Each SoC builds out-of-tree (`O=`) in `output/build-<soc>/`, and its
  `.config` stays there.

Build environment:

- `build.sh` first builds the patched gzip (`WSIZE=0x2000`) from
  `extras/gzip-1.11`. Set `GZIP_REBUILD=1` to force a rebuild.
- CI runs with `/bin/sh` symlinked to bash, because vendor recipes use
  bash-isms.
- CI also needs `pycryptodome`, `u-boot-tools`, `device-tree-compiler`,
  `lzop`, bison/flex and libssl-dev.

There are **no `configs/*_defconfig` for most SoCs**. The ones in `configs/`
are vendor leftovers, apart from the cv608/cv610 `_openipc_` ones. For each
image, `build.sh` builds `.config` by concatenating these, later lines
winning, and then runs `olddefconfig`:

1. `openipc/openipc_config`: the base for every SoC.
2. `openipc/<soc>_config`: the gk7205v5xx SoCs share `xm720xxx_config`, and
   the GK7206 dies share `gk7206v100_config`.
3. `openipc/nand_config`, for NAND images only.
4. `CONFIG_PRODUCT_SOC="<soc>"`.

`openipc/<soc>_reginfo.bin` becomes `$O/.reg`, the DDR/pinmux table spliced
into the first stage. `build.sh` has one function per family (`build_v500`,
`build_nor_ddr`, `build_nor_splice`, `build_xmedia`, `build_xmorca`), because
each SDK generation packages its image differently. The SoCs whose boot ROM
starts a signed GSL (cv610/cv608, hi3519dv500) are rows of `BOOTIMG_TABLE`
instead -- SoC, DDR binning, DDR table, arch, packer, GSL source -- built by
the one `build_bootimg`.
`hi3536v100` is the Hi3536 V100 (quad Cortex-A17, DDR at 0x40000000, SDK
V2.0.2.0), a die of its own: not `hi3536dv100`/`hi3536cv100`. Its first
stage (`arch/arm/cpu/armv7/hi3536v100`) runs the SDK's reg_info table from
an 8 KiB blank zone, then the SDK's SVB, DDR PLL init and DDR training.
`hi3531a` (dual Cortex-A9, DDR at 0x40000000) has no SDK of its own here: its
vendor U-Boot is a target of the Hi3521A SDK V1.0.5.0's tree, which the
first stage (`arch/arm/cpu/armv7/hi3531a`), board and VO come from. That SDK
ships no Hi3531A register table, so `openipc/hi3531a_reginfo.bin` is the one
in the flash of XiongMai's AHB7016T-MH-V2 (its 1 GiB, two DDR PHYs, pad mux).
`hi3536dv100` also covers the Hi3536E (Hi3536ERBCV100), a die variant that reads
0x02000000 at SYSCTRL+0xEE0 (plain boards read 0x01000000). Its first stage runs
`hi3536e_ddr_config()` (`lowlevel_init_v300.c`) before DDR training, with the
E's PLL, DMC and PHY values from the upstream 2010.06 tree. The chip-ID check
stays in `start_ddr_training()`; the function itself is in `.text.hi3536e`,
which `mini-boot.lds` places after `init_registers()`, behind `uart.o` (used
only by the flash-boot flow). Everything a plain die runs before returning to
the BootROM must fit the first 0x5000 bytes, the limit burn's profile sends,
and the link fails if it does not; with gcc 15 it ends at 0x4f54. On an E die
a BootROM UART download must send more (to about 0x51c8; defib sends 0x6000).

Several SoCs share one board and binary and differ only in fragment and
reginfo. For example, `hi3516cv100`/`hi3518*v100` all build
`u-boot-hi3518ev100.bin`. `hi3518ev200` also builds `u-boot-hi3518ev200-ddr3-nor.bin`:
the same image with `hi3516cv200_reginfo.bin`, the DDR3 table. Its own table is
DDR2 (0x20111050 = 0x15) and leaves a DDR3 board's memory down.

**Hard size limits**: a NOR image may be at most 256 KiB, because env starts
at 0x40000; hi3519dv500, whose boot partition is 512 KiB (env at 0x80000,
firmware at 0xc0000, see `OPENIPC_KERNADDR`), at most 512 KiB. A NAND image may be at most 768 KiB. CI rejects an oversized
image, because flashing one overwrites env and bricks the camera.

**Verification** (there are no unit tests):

- **QEMU smoke**: CI boots each NOR image in widgetii/qemu-hisilicon. It
  passes only on `Hit Ctrl-C to stop autoboot`, not on the banner.
- **Hardware**: load the image into RAM with `defib` before writing flash.
- Commit bodies state which check was done, or say "Build-tested only".

## The OpenIPC boot layer

This is the code with no SDK or mainline counterpart, and most changes touch
it.

- **The OpenIPC layer is not on this branch.** `common/openipc.c`,
  `include/openipc.h`, the default environment in
  `include/configs/openipc-common.h` and the options they need in
  `openipc/common.config` are the one copy every SoC family shares: `shared/`
  on the `openipc` branch (`git show origin/openipc:shared/README.md`).
  `build.sh` lays it over this tree before it builds and appends
  `common.config` after a SoC's fragments. Change it there; the overlaid
  files are in `.gitignore`, and `OPENIPC_SHARED=<dir>` builds with a local
  copy.
- `include/configs/openipc-hisilicon.h` is this family's side: its settings
  (ATAGs, the NOR environment's place, the init RAM, `VENDOR`) and the
  shared environment's parameters (`OPENIPC_BASEADDR`, `OPENIPC_OSMEM`,
  `OPENIPC_CONSOLE`, `OPENIPC_SFC_NOR`/`_NAND`, ...). Per-SoC headers define
  `OPENIPC_*` overrides and include it last. They must never define
  `CONFIG_EXTRA_ENV_SETTINGS`, `CONFIG_BOOTARGS` or `CONFIG_BOOTCOMMAND`.
- `common/openipc.c` holds the OpenIPC boot logic, entered from each board's
  `misc_init_r()` via `openipc_helper()` (`MISC_INIT_R` is set by
  `common.config`):
  - **NOR**: `firmware_scan()` locates the kernel and squashfs, then sets
    `kernaddr`/`kernsize` and rebuilds `mtdparts`.
  - **NAND**: it attaches UBI and requires a UBIFS `rootfs` volume holding
    `/boot/fitImage` or `/boot/uImage`. There is no kernel volume.
  - **Broken firmware**: the scan sets `bootfail`, and `firmware_recovery()`
    tries SD/USB.
  - **Boot loops**: past `bootlimit` (the DRAM bootcount word at
    SDRAM + 0x1f20000, cleared by openipc-failsafe), `altbootcmd` asks the
    server for `recovery-<mac>.scr`, then `recovery-<soc>.scr`, and runs
    the one it gets; with none it boots the same kernel with `failsafe`.
- OpenIPC also changed these Kconfig defaults:
  - autoboot stops on Ctrl-C only;
  - `silent=1` suppresses console output;
  - `CMD_ECHO` is enabled;
  - the prompt is `OpenIPC # `.

**Saved environments must keep working.** Cameras upgraded from the old
per-SoC OpenIPC bootloaders (u-boot-gk7205v200, u-boot-hi3516ev200,
u-boot-xmedia and others) keep their env. That env may lack `mtdids` or
`loadkernel`, or carry retired commands, which `retired_env_migrate()` (shared) rewrites. So:

- Fall back to the controller name (`sfc`, or `hi_sfc` on HiSilicon).
- Inline commands rather than `run` a variable that may not exist.

Firmware, sysupgrade and openipc.org depend on two layouts. Do not change
either:

- the NAND layout `768k(boot),256k(env),-(ubi)`, with the kernel inside the
  rootfs;
- the NOR offsets (`openipc-hisilicon.h` and the shared defaults).

## Boot logo (Hi3536DV100, Hi3536CV100, Hi3536 V100, Hi3521DV100/Hi3520DV400, Hi3520DV100/DV200, Hi3515AV100, Hi3535, Hi3521V100, Hi3520AV100, Hi3521A, Hi3520DV300, Hi3531A)

The same `bootlogo` as the SigmaStar SSR621Q (`openipc-sigmastar`,
`cmd/ms_bootlogo.c`): same command, env and default.

- `preboot=run showlogo`, `showlogo=bootlogo`: the OpenIPC logo, drawn at
  the output's size (`hi_logo.c`, outlines in `hi_logo_paths.h` from
  `openipc/tools/logo/gen-logo.py ... hi`), on the graphics layer that is
  Linux's fb0, as ARGB8888. `$dispmode` picks the mode (720p60 by
  default); `setenv showlogo true` turns it off; `bootlogo <addr>` shows a
  baseline JPEG decoded by the SoC's JPGD on the video layer instead.
- The vendor's VO driver per die and its hdmi_v2 boot path drive VGA and
  HDMI together. HDMI reads no EDID; every wait (DDC, JPGD) is bounded.
- Hi3521DV100 and Hi3520DV400 (one die) build Hi3536CV100's `hi3536c/`
  VO and hdmi_v2 `product/hi3536c`: the vendor's hi3521d copies differ only
  in names and the HDMI PHY reset, keyed to `CHIP_TYPE_hi3521dv100`.
- The Hi3520D dies (the vendor's "hi3520d" U-Boot served Hi3520D and
  Hi3515A) show the drawn logo only; their vendor JPEG path is a software
  decoder. Their vendor HDMI driver is Silicon Image's non-GPL code and
  is not here: `hi3520d_hdmi.c` (`HI3520D_HDMI`, Hi3520DV100/DV200 and
  Hi3515AV100, the same die) is a clean-room start of the SiI9134 core
  written from public sources (OMAP4's hdmi4_core in Linux, the SiI9134
  data sheet, qemu-bench's model). Keep it that way: do not open or copy
  the vendor tree's `product/hiosd/hdmi/` for it.
- The Hi3536 V100 (`hi3536v100/`) shows both pictures, on VGA and HDMI.
  Its HDMI TX is another Silicon Image core (HiSTB's "imagev200"), driven
  by the vendor's own U-Boot boot path in `hdmi_hi3536v100/`
  (`product/hiosd/hdmi/hi3536`: boot_hdmi_intf.c, the HAL and the SiI
  TX/video path/CRA modules; no HDCP, CEC, MHL, EDID or audio). By the
  maintainers' decision it ships under U-Boot's GPL, as it did inside the
  vendor's U-Boot; each file keeps its original header under an SPDX line.
  That decision is for this die only: the Hi3520D rule above stands. Its
  JPGD is `jpegd/`'s.
- Hi3535 (`hi3535/`, its own VDP register file at 0x205c0000) is drawn
  logo only too, on DHD0 and G0: its vendor U-Boot decodes JPEG in
  software and its vou.c has no video layer path (the die has a JPGD at
  0x20670000, whose layout against `jpegd/` is not checked). Its HDMI is
  the same SiI core as the Hi3520D's, at 0x20100000 per the data sheet
  (the vendor vou_hal.c's 0x201f0000 is a Hi3520D leftover, GPIO10 here),
  fed YCbCr 4:4:4 on a 30-bit bus, so `hi3520d_hdmi.c` sends YCbCr and
  enables the HDMI clocks in PERI_CRG15 under `CONFIG_TARGET_HI3535`. Its
  vendor HDMI driver is Silicon Image's too: same rule.
- Hi3521V100 and Hi3520AV100 are one die, the vendor's "godarm", which
  the Hi3520D was derived from (see "The godarm die" below). Its VO is
  `godarm/` (the vendor's product/hiosd/vo/godarm), and its HDMI the same
  SiI core at 0x205d0000, started by `hi3520d_hdmi.c` too. Drawn logo
  only: its vendor U-Boot decodes JPEG in software and has no driver for
  the die's JPGD (0x10170000).
- The Hi3521A die (Hi3521A, Hi3520DV300) has the Hi3536s' JPGD and the
  Hi3520D's Silicon Image HDMI core (at 0x13010000): its vendor HDMI
  driver is not here either, and `hi3520d_hdmi.c` starts it the same
  way. The same rule holds for its `product/hiosd/hdmi/hi3521a`.
- The Hi3531A (`hi3531a/`, DHD0 with G0 and VHD0) has the same JPGD and
  the same HDMI core at 0x13010000, fed YCbCr like the Hi3535's, its
  clocks and resets in CRG42: `hi3520d_hdmi.c` again, and the same rule
  for `product/hiosd/hdmi/hi3531a`.
- The picture is in the top 8 MiB of DRAM: `board_get_usable_ram_top()`
  keeps U-Boot below it, and it is the end of the MMZ that
  `load_hisilicon` gives the media heap (`mem=${osmem}` is the bottom).
- `board_quiesce_devices()` turns VO and HDMI off before Linux: the
  vendor `open_vou` skips programming the output mode of a device it finds
  enabled ("Vo device has enabled in uboot").
- `HI_VO`, `HI_JPEGD`, `CMD_HI_BOOTLOGO`, `USE_PREBOOT` in
  `openipc/<soc>_config`; `showlogo`/`preboot` are added to a saved env
  that lacks them, without saving (`openipc_helper()`). The shared layer
  keys this to `OPENIPC_BOOTLOGO`, which `CMD_HI_BOOTLOGO` selects, as each
  family's bootlogo command does on its branch.

## The godarm die (Hi3521V100, Hi3520AV100)

The Hi3521 SDK (V1.0.8.1) builds one U-Boot for both (`godarm_config`
and `godcare_config` differ only in where `CONFIG_GODARM` is defined);
only the DDR table differs: `hi3521v100_reginfo.bin` is
`reg_info_930_310_620_ddr0_slow.bin`, `hi3520av100_reginfo.bin`
`reg_info_Hi3520A_930_310_620_ddr.bin`. They build on the Hi3520D's board
and first stage (`TARGET_HI3520DV100_FAMILY`; godarm's start.S,
lowlevel_init and timer are the Hi3520D's), and `TARGET_HI3521V100_FAMILY`
marks what differs:

- clocks: bus = APLL / 6 (310 MHz), timers and UART at bus / 2; the UART
  clock select is CRG 0xe4 bit 13, not 14;
- SPI NOR: the controller before HISFC350 (`hisfc300new` in the SDK):
  VERSION reads 0x300, VERSION_SEL = 1 selects the v350 registers, no
  DMA, so `hisfc350` writes through the command buffer and reads through
  the memory window; 24 or 100 MHz;
- Ethernet: a Synopsys GMAC behind the TOE ("TNK"), one MAC, RGMII,
  through `drivers/net/histmmac` (the Hi3536 V100's port of the vendor
  stmmac driver) with `sys_godarm.c`: the link goes into CRG 0xec with the
  MAC interface held in reset (0xcc bit 5);
- VO and HDMI, above. MACH_TYPE_GODARM is 8000, the Hi3520D's number.

## Conventions

- `.gitignore` keeps mainline's `.*` rule, so new files under `.github/`
  need `git add -f`.
- One topic per commit, in the form `<area>: <what changed>` (`nand:`,
  `openipc:`, `hinfc301:`, `fmc100:`, `xmorca:`, `ci:`). The body explains
  the failure on real cameras, the root cause, and what was verified on
  which board.

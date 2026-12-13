# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this branch is

`openipc-xm` is OpenIPC's U-Boot for Xiongmai's own camera SoCs: XM510, XM530
and XM550, the V200 series (XM530V200, XM533, XM535, XM232), the AHD DVR
chips XM8520D and XM8521DV200, and the NVR chips XM8536D and XM8536E. It is **mainline U-Boot v2022.10**, the same release as
`openipc-hisilicon`, with:

- the OpenIPC boot layer, carried over from `openipc-hisilicon`;
- the XM SoC support, ported from the vendor SDKs' U-Boot 2014.04 trees.

None of the HiSilicon/Goke vendor code comes along.

CI and user docs live on the `openipc` branch:

- `.github/workflows/ci.yml` only calls `build-xm.yml@openipc`.
- The `openipc` branch has its own `CLAUDE.md`, on the workflow invariants:
  `git show origin/openipc:CLAUDE.md`.
- `git show origin/openipc:shared/README.md` covers the OpenIPC layer
  (default environment, `common/openipc.c`, env compatibility). `build.sh`
  lays it over this tree from `shared/` on the `openipc` branch; this
  branch sets only its `OPENIPC_*` parameters, in `xm530.h`. The RAM
  build keeps the layer but no environment in flash, no `misc_init_r` and
  no autoboot, so nothing writes the flash unasked: `build.sh` appends
  `xm_ram_config` after the shared `common.config`, which turns those on.

Adding or dropping a SoC needs both branches:

- here: `build.sh` (`build_soc`, `ALL_SOCS`) and `openipc/<soc>_config`;
- there: `build-xm.yml`'s matrices and the README.

## Relationship to mainline

```sh
git diff --stat v2022.10 HEAD                  # the whole delta, small
git diff --diff-filter=M v2022.10 HEAD         # the mainline files we patched
```

**Added**

| Area | Location |
| --- | --- |
| SoC: PLL and DDR bring-up, timer, reset, DRAM size, SDHCI glue | `arch/arm/mach-xm/` (`ARCH_XM`; `TARGET_XM510`/`XM530`/`XM550`, the V200 series, `TARGET_XM8520D` (`xm8520d.c`, the XM530's uPCTL) and `TARGET_XM8521DV200` (`v200.c`, a uMCTL2 at 0x20040000); register map in `include/mach/xm.h`) |
| Boards: `board_init`, `misc_init_r` → `openipc_helper()`, `board_eth_init` with the PHY reset / MAC glue | `board/xiongmai/{xm510,xm530}/`. XM550 uses the xm530 board with `XM_DDR3` |
| Memory map, console, timer, the OpenIPC layer's parameters | `include/configs/xm530.h`, ending in `#include "openipc-common.h"`; `xm510.h` includes it |
| SPI NOR controller, v1 (XM510) and v2 (XM530/550), non-DM | `drivers/mtd/spi/xmsfc.c`. It provides `spi_flash_probe()` and fills `mtd->_read/_write/_erase`, so mainline's non-DM `spi_flash_*()` wrappers, `sf` and env-in-SPI-flash work without the SPI and spi-nor layers |
| OpenIPC boot layer | laid over the tree by `build.sh` from `shared/` on the `openipc` branch |
| Kconfig fragments and the build | `openipc/`, `build.sh` |

**Patched mainline files**, each small:

- `arch/arm/{Kconfig,Makefile}`: the `ARCH_XM` hook.
- `common/{Kconfig,Makefile}`: `OPENIPC`, `PRODUCT_SOC`, `PRODUCT_SOCMODEL`.
- `drivers/mtd/spi/{Kconfig,Makefile}`, `cmd/Kconfig` (`CMD_SF`) and
  `env/Kconfig` (`ENV_IS_IN_SPI_FLASH`): accept `XMSFC_SPI_NOR`.
- `drivers/net/Kconfig`: `NETDEVICES` selects `DM_ETH` only when `DM` is on.
  That keeps DesignWare on the legacy `designware_initialize()` path with DM
  off, while driver-model boards keep `DM_ETH`.
- `drivers/serial/serial_pl01x.c`: the non-DM driver's `base_regs` and
  `pl01x_type` were `.data` variables set at init. Before relocation those
  writes go nowhere (see below), so the console stayed silent. They are now
  compile-time constants, which is what they always were.

Unlike `openipc-hisilicon`, no mainline file is replaced by an older vendor
copy. Ethernet (DesignWare), SD (SDHCI, which is what the vendor's "arasan"
driver programs), the console (PL011) and the timer (SP804 via `lib/time.c`
and `CONFIG_SYS_TIMER_*`) are mainline drivers.

## Running in place: the constraint that shapes everything

The boot ROM jumps straight into SPI NOR, and U-Boot runs from the flash
controller's read window until it relocates:

- **XM510:** `SYS_TEXT_BASE=0x0`, the v1 window.
- **XM530/550:** `SYS_TEXT_BASE=0x08000000`, an alias of the v2 window at
  0x60000000.
- **V200 series:** `SYS_TEXT_BASE=0x60000000`, the window itself, as their
  vendor U-Boots are linked; qemu starts them there.
- **XM8520D and XM8521DV200:** `SYS_TEXT_BASE=0x60000000`, as the V200
  series. The XM8520D is not `XM_V200` (it has the XM530's uPCTL and MAC)
  but has the 24 MHz reference too (`XM_XCLK`).
- **XM232:** `SYS_TEXT_BASE=0x60000020`. Its flash starts with a fixed
  32-byte header (two signature words, then zeros) that every vendor image
  carries; `build.sh` puts it in front of `u-boot.bin`, and qemu's `xm232`
  enters behind it.

The link address must equal the run address, because `relocate.S` does no
position-independent fixups. The only RAM before DDR is a 4 KiB SRAM at
0x04000000. Consequences:

- **`lowlevel_init`** (`arch/arm/mach-xm/lowlevel_init.S`) overrides the weak
  armv7 one. It runs `xm_early_init()` on an SRAM stack (0x04001000): timer,
  PLLs, then **DDR**. That code must use no global data and write no `.data`
  or `.bss`. `CONFIG_SYS_INIT_RAM_ADDR` is then in DDR, so `board_init_f()`
  and `SYS_MALLOC_F` work as on any board.
- **Writes before relocation are silently lost:** the window ignores them, and
  qemu logs them only with `-d guest_errors`. Any driver or code that stores to
  a global before relocation breaks; the PL011 fix above is the example.
- **No compressed image.** The flashable image is `u-boot.bin` as linked; there
  is no `u-boot-z` as on HiSilicon. The NOR image must stay ≤ 256 KiB (env at
  0x40000), so check sizes after enabling anything. Thumb-2 and
  `CC_OPTIMIZE_FOR_SIZE` are on.
- **xmsfc register operations take the window out of bus-read mode.** The
  driver restores it (`xmsfc_bus_mode()`) after every v2 operation, and only
  ever runs after relocation, from DDR.

## The V200 series

XM530V200, XM533, XM535 and XM232 (`TARGET_XM530V200`/`XM533`/`XM535`/
`XM232`, all `XM_V200`) share the XM530's flash controller, UART, timer and
board file, and differ in:

- **DDR:** a DesignWare uMCTL2 at 0x20050000 (PHY 0x20058000, glue
  0x2005C000), not the uPCTL. `arch/arm/mach-xm/v200.c` keeps each vendor
  build's bring-up as a register program (writes, polls, read-modify-writes,
  delays), taken from the vendor U-Boot running in qemu-bench and checked
  against its disassembly. The vendor routine branches only on its
  arguments (DDR rate, density), so the program is the routine.
  - XM530V200: DDR3-1866, 128 MiB (`xm530v200`).
  - XM533: DDR2-1066, 64 MiB (`xm533`).
  - XM535D1: DDR2-1333, 64 MiB (`xm535d1`).
  - XM535D2: DDR3-1866, 128 MiB (`xm535d2`).
  - XM535W1: DDR2-1066, 64 MiB (`xm535w1`): the D1's program at its own PLL C,
    less four writes the W1's older (2024) routine does not make.
  - XM232: DDR2-1333, 64 MiB (`xm232`), from its U-Boot 2016.11: the same
    `ddr_init(1333, 0, 64)` call as the D1's, but that tree's routine, with
    its own order and extra PHY and glue writes. Its PLL code sets A and C
    only. qemu-bench's `xm232` runs the vendor U-Boot and this one to the
    same 102 PLL and DDR writes.
  The XM535 chips are distinct (`XM535D1`/`D2`/`W1` under `TARGET_XM535`), as
  the vendor's U-Boots and firmware are, and `soc` names the chip; nothing
  probes which one is fitted.
- **Clocks:** a 24 MHz reference (UART and SP804), not 12 MHz; the XM535's
  PLLs are programmed differently from the other two.
- **Ethernet:** an external RMII PHY, pads 0x200-0x220 and 0xC48, reset on
  pad 0x224; no MAC glue at 0x10014000.
- **SD:** the XM533's card slot is the second controller, 0x50200000.

## The DVR chips

- **XM8520D** (`TARGET_XM8520D`, kernel machine `xm580`): the XM530's clock
  block, uPCTL and MAC with its internal PHY, with a 24 MHz reference.
  `arch/arm/mach-xm/xm8520d.c` has its PLLs (one picked by a board strap on
  GPIO +0x408, as the vendor's) and DDR3 on four byte lanes. One program
  serves the 128 MiB and 256 MiB boards; `dram_init()` finds the size.
- **XM8521DV200** (`TARGET_XM8521DV200`, `XM_V200`, kernel machine
  `xm8520v200`): the V200 code with the uMCTL2 at 0x20040000, DDR3-1600 on
  four AXI ports (its vendor first stage's routine, a register program in
  `v200.c` like the V200 series'), five PLLs, and an external RMII PHY
  (pads 0x204-0x23c and 0xC4C, its reset on pad 0x200).
- **XM8536D** (`TARGET_XM8520D` + `XM8536D`): an NVR on the XM8520D's
  silicon family (kernel machine `xm580`). Its vendor U-Boot makes the
  XM8520D's PLL, DDR and pad writes, so it is the XM8520D build with its
  own `soc` and `osmem`.
- **XM8536E** (`TARGET_XM8521DV200` + `XM8536E`): an NVR on the
  XM8521DV200's family (kernel machine `xm8520v200`). Its first stage runs
  the same uMCTL2 routine at rate 1866 instead of 1600 (other timings,
  fewer PHY writes), two PLL values differ, and board_init sets pads 6
  and 7.
- None of the four muxes the flash pads 9-14. The vendor U-Boots set up
  display pins for their boot logo, which Linux's display drivers then
  take as they are; board_init sets them the same way.
- qemu-bench's `xm8520d`, `xm8521dv200` and `xm8536e` run the vendor
  U-Boots and these to the same PLL and DDR writes (78 for the XM8520D and
  XM8536D, 129 for the XM8521DV200, 123 for the XM8536E) and the same pad
  writes. The vendors' boot-logo and USB clock and reset writes are left
  to the kernel drivers and `load_xiongmai`.

## No SPI NAND

There are only NOR images. No XM530/XM550 board with SPI NAND has turned
up, and the OpenIPC XM530 kernel has no SPI NAND driver. `openipc.c`'s NAND
paths (`CONFIG_FMC_SPI_NAND`) are never built here.

## Build

```sh
bash build.sh               # xm510 xm530 xm550; continues past failures, exits non-zero if any failed
bash build.sh xm530         # one or more SoCs (CROSS_COMPILE defaults to arm-linux-gnueabi-)
```

- Output: `output/u-boot-<soc>-nor.bin`, built out of tree in
  `output/build-<soc>-nor/`.
- `.config` is `openipc/openipc_config`, then `openipc/<soc>_config`, then
  `olddefconfig`. A later line
  wins. The "override" warnings are that layering.
- There are no `configs/*_defconfig` for these targets.
- The host toolchain must match CI (Ubuntu `gcc-arm-linux-gnueabi`). A Docker
  image with it works:
  `docker run --rm -u $(id -u):$(id -g) -v $PWD:/src -w /src <image> bash build.sh`.

## Verification

The emulator is widgetii/qemu-hisilicon, with machines `xm510`, `xm530` and
`xm550`. They boot the image in place from `-M <soc>,flash-file=<8 MiB image>`,
with the reset vector at the window or alias, exactly as silicon does.

- **CI smoke:** pass on `Hit Ctrl-C`.
- **Checks to run by hand:**
  - `sf erase/write/read` + `cmp.b` with an unaligned length;
  - `saveenv` + `reset`;
  - a full 8 MiB image (U-Boot at 0, `uImage` at 0x50000, rootfs at 0x250000,
    from OpenIPC/firmware `latest` `openipc.<xm510|xm530>-nor-lite.tgz`;
    XM550 uses xm530) reaching `login:` with `mem=` first on the kernel
    command line;
  - TFTP recovery from an empty flash
    (`-nic user,net=192.168.1.0/24,host=192.168.1.107,tftp=<dir>`);
  - the boot limit: two `reset`s, then `altbootcmd` with `failsafe`.
- **SR3.WPS:** `-global xm-sfc.wps=on` powers the part up as Xiongmai
  bootloaders leave it, with per-block locks on. `xmsfc_unprotect()` must clear
  it before writes land.

- **SD recovery:** a FAT card (`-drive if=sd,file=<image>,format=raw`) with
  `*.img` files: each valid uImage whose load address and size fit the flash
  has its payload written there unless it is already on the flash; the
  boot then goes on.

**What qemu does not check:** DDR training values, the v2 bus-read restore and
PHY/MDIO timing are acked instantly. A change to those needs a real board.

## Things to keep

- `mem=` must stay the **first** kernel argument. `load_xiongmai` places the
  vendor MMZ from `$1` of `/proc/cmdline`.
- `osmem` (`OPENIPC_OSMEM`) is per chip. On the V200 series and XM232 the rest
  of DDR, the MMZ, holds the open media pipeline (libxmv200), and each value is
  the largest Linux share with which that pipeline starts the chip's streams
  and a JPEG snapshot, measured in qemu-bench with the chip's largest sensor
  libxmv200 supports on it where that works (XM533 and XM535W1: SC500AI) and
  its reference board otherwise. Too large a share shows as "mmz: out of
  memory" and "venc N: create failed". Change a value only with the same
  measurement; a saved environment keeps its own `osmem`. The DVRs' are
  their vendors' (XM8520D 68M, XM8521DV200 100M, XM8536D 136M, XM8536E
  145M). With them, in qemu-bench,
  the vendor DVR application on the open drivers streams channel 1 over RTSP
  and shows its channels on the display: the XM8520D on 128 MiB (its smaller
  boards), the XM8521DV200 on 256 MiB, where a JPEG snapshot works too.
- The MTD name is `xm_sfc`, the vendor kernel driver's (`OPENIPC_SFC` in
  `xm530.h`).
- The end of the DDR is kept past the MMZ (`mach-xm/soc.c`): 32 KiB for
  ramoops, then the boot counter's page; the counter alone on the XM510,
  whose 3.0 kernel has no pstore ramoops. `bootm` appends `bootcount=` and,
  on the 3.10 dies, `ramoops.mem_address=`/`ramoops.mem_size=`. The
  firmware's `load_xiongmai` stops the MMZ where the block starts, and its
  `openipc-failsafe` clears the counter. U-Boot relocates below the block.
- The vendor's `ATAG_XMINFO` is not passed. The OpenIPC XM kernels only show it
  in `/proc/xm/xminfo`.

## Conventions

- One topic per commit, `<area>: <what changed>` (`xm:`, `xmsfc:`, `openipc:`,
  `serial:`, `ci:`).
- Bodies say what was verified, and where (qemu machine, or board).

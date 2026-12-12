# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this branch is

`openipc-gk710x` is OpenIPC's U-Boot for Goke's own ARM1176 camera SoCs, the
GK7101 and GK7102. These are not the HiSilicon-derived GK7205/GK7605 that
`openipc-hisilicon` covers. The tree is **mainline U-Boot v2022.10**, the
same release as `openipc-hisilicon` and `openipc-xm`, plus:

- the OpenIPC boot layer, carried over from `openipc-xm`, which took it from
  `openipc-hisilicon`;
- the GK710x support, written from the vendor SDK (`GK710X_LinuxSDK_v2.0.0`,
  U-Boot 2012.10 and Linux 3.4.43).

No vendor driver comes along. The vendor's HAL blob is carried, for the
kernel only (see below).

CI and user docs live on the `openipc` branch:

- `.github/workflows/ci.yml` only calls `build-gk710x.yml@openipc`.
- `git show origin/openipc:CLAUDE.md` covers the workflow invariants.
- `git show origin/openipc:shared/README.md` covers the OpenIPC layer
  (default environment, `common/openipc.c`, env compatibility). `build.sh`
  lays it over this tree from `shared/` on the `openipc` branch; this
  branch sets only its `OPENIPC_*` parameters.

Adding or dropping a SoC needs both branches:

- here: `build.sh` (`build_soc`, `ALL_SOCS`), `openipc/<soc>_config` and
  `openipc/<soc>.rvs`;
- there: `build-gk710x.yml`'s matrices and the README.

The later GK710xS die is supported too: targets `gk7101s` and `gk7102s`
(OpenIPC/firmware's `gk7102s`). The GK7102C is the same family -- its vendor
U-Boot carries the S HAL word for word -- and runs the `gk7102s` image. See
"The GK710xS" below.

## Relationship to mainline

```sh
git diff --stat v2022.10 HEAD                  # the whole delta, small
git diff --diff-filter=M v2022.10 HEAD         # the mainline files we patched
```

**Added**

| Area | Location |
| --- | --- |
| SoC: clocks, timer, watchdog reset, DRAM size, pin functions | `arch/arm/mach-gk710x/` (`ARCH_GK710X`; `TARGET_GK7101`/`GK7102`; register map in `include/mach/gk710x.h`) |
| Kernel hand-off: HAL blob, U2K words | `arch/arm/mach-gk710x/kernel.c`, `hal_data.h` |
| Board: GPIO maps, internal Ethernet PHY, `misc_init_r` → `openipc_helper()` | `board/goke/gk710x/` |
| Memory map, console, timer, the OpenIPC layer's parameters | `include/configs/gk710x.h`, ending in `#include "openipc-common.h"` |
| SPI NOR controller, non-DM | `drivers/mtd/spi/gk_sflash.c` (`GK_SFLASH`). It provides `spi_flash_probe()` and fills `mtd->_read/_write/_erase`, as `xmsfc` does on `openipc-xm` |
| OpenIPC boot layer | laid over the tree by `build.sh` from `shared/` on the `openipc` branch |
| Kconfig fragments, boot header, the build | `openipc/`, `build.sh` |

**Patched mainline files**, each small:

- `arch/arm/{Kconfig,Makefile}`: the `ARCH_GK710X` hook.
- `common/{Kconfig,Makefile}`: `OPENIPC`, `PRODUCT_SOC`, `PRODUCT_SOCMODEL`.
- `drivers/mtd/spi/{Kconfig,Makefile}`, `cmd/Kconfig` (`CMD_SF`) and
  `env/Kconfig` (`ENV_IS_IN_SPI_FLASH`): accept `GK_SFLASH`.
- `drivers/net/Kconfig`: `NETDEVICES` selects `DM_ETH` only when `DM` is on,
  as on `openipc-xm`.
- `drivers/net/designware.c`: the non-DM `designware_initialize()` uses an
  MDIO bus the board has already registered under the device's name. The
  GK710x PHY is not on the MAC's MDIO lines.

The console (NS16550), the timer (`lib/time.c` over a raw counter) and
Ethernet (DesignWare) are mainline drivers.

## The HAL, and why there is no vendor driver

The vendor U-Boot and kernel never touch a register directly. Every access
goes through a HAL blob, written against a fictitious map (AHB `0x90000000`,
APB `0xA0000000`). The HAL:

1. moves each block to its real place;
2. reorders registers inside some blocks;
3. permutes the bits of some registers (RCT PLLs, timer and watchdog
   control, pad control).

This tree programs the silicon directly. Every address and value in
`include/mach/gk710x.h`, `soc.c` and `board/goke/gk710x/gk710x.c` is the
store the HAL itself makes. It was found by executing the HAL's `hw_writel`
under Unicorn (qemu-hisilicon `qemu-boot/gk710x-halmap.py`). To port another
vendor register write, run it through the HAL the same way. Do not guess
from the vendor `*_reg.h`.

The kernel still needs the blob (see "Hand-off to the kernel").

## Boot

- The mask ROM reads the header at flash offset 0. It runs the register
  writes and polls listed there (eFuse, DDR PHY, DDR controller), copies
  U-Boot to `0xC0800000` (`SYS_TEXT_BASE`) and starts it.
  - DDR is up before the first instruction, so there is no SPL, and
    `lowlevel_init` is empty.
- `openipc/gk710x-image.py` builds that header:
  - the words around the table are as in every SDK prebuilt and camera
    flash seen;
  - the table is `openipc/<soc>.rvs`, taken from the SDK's prebuilt
    U-Boots, with the eFuse lines as GK7102 cameras in the field have
    them (no write to `0x6000B100`; wait for `0x6000B104 == 3` after
    starting the load). A GK7102 with the SDK's lines did not start;
  - GK7101 and GK7102 differ only in the DDR controller word at
    `0x60004004` (128 vs 64 MiB). `dram_init()` reads the same word back.
- **Byte order.** The flash controller packs bytes MSB first. U-Boot, the
  ROM and the vendor kernel all move whole little-endian words through it, so
  the chip holds every 32-bit word byte-swapped, everywhere: boot image,
  env, kernel, rootfs. A programmer's dump reads as big-endian ("GK7101" in
  a hex editor, "sqsh" for a squashfs).
  - **Every published file is in CPU order**: `u-boot-<soc>-nor.bin`, as
    `gk710x-image.py` writes it, like OpenIPC/firmware's uImage and rootfs.
    They load by tftp, mmc or usb and go to flash with `sf write` or SD
    recovery as they are. Through the drivers the flash reads and writes in
    CPU order; `gk_sflash.c` never swaps a read.
  - **Programmer and qemu `flash-file=` images are in chip order**, the
    whole image: lay the CPU-order files out at their offsets, then swap
    every word, `objcopy -I binary -O binary --reverse-bytes=4 full.bin
    programmer.bin` (the openipc branch's README has the full recipe). The
    same command turns a programmer's dump back into CPU order. Writing
    the files with a programmer as they are puts them on the chip
    unswapped: the ROM finds no boot header, U-Boot no kernel.
  - A programmer image written through the driver anyway (`sf write`, SD
    recovery) is recognised by the swapped magic at 0 and swapped back: the
    boot image however the caller splits it, the whole write when one write
    covers more. `sf update` of a whole chip-order image therefore only gets
    the boot image right. The vendor U-Boot's flash write does the same
    (`check_magic_number()` in its `gk7101_sflash.c`).
  - `gk_sflash.c` keeps the word mapping for unaligned offsets as well:
    whole words only, writes padded with `0xff`.

## Hand-off to the kernel

The vendor kernel, OpenIPC's `gk7102` included, needs more than ATAGs.
`board_prep_linux()` in `mach-gk710x/kernel.c` provides:

- **The HAL** at `0xC0012000`, with its address in U2K word `0xC0000008`.
  The kernel calls `hal_init()` first thing and refuses a HAL older than
  20160324. The carried one is 20160913.
- **U2K words** at `0xC0000000`:
  - total DDR in MiB;
  - `mem=` in bytes, from `osmem`;
  - the bitstream buffer, from `bsbsize`;
  - `phytype`;
  - the `0x7101` valid marker.

  The kernel places BSB, DSP and USR memory from these. `mem=` on the
  command line still sets the kernel's own size.
- **The GPIO map** (vendor `gpio_cfg_t`) in the top 64 KiB of DDR.
  - The kernel configures every pin from it ("gpio map get from uboot"):
    sensor I2C and reset, IR cut, SD, Ethernet LED and PHY clock.
  - Without it a camera boots with no sensor bus.
  - `board_get_usable_ram_top()` keeps U-Boot below that 64 KiB.

The SDK's 20-odd board GPIO headers come down to two layouts
(`board/goke/gk710x/gpio_map.c`):

- `v2`, the default: rb-sc1035 v2.1, sc1045, imx225, ov9750, jxh42 v2.0,
  gc1024, GK7101 rb-ov2710 v2.2;
- `v1`: rb-ov9712, ar0130, jxh42 v1.0, GK7101 imx222.

`gpiomap=v1` in the environment selects the second. Other vendor boards
(EVBs, rb-ov2710 v1/v2.0/v2.1, ps1210, bg0703, ar0230) have other maps and
are not covered.

U-Boot itself sets only GPIO 48, the internal PHY's reference clock, the
same in both layouts. It does not apply the whole map, as the vendor U-Boot
did. The two layouts put UART0 on different pins, so with the wrong default
a v1 board would lose its console before `gpiomap=v1` could be set. A v1
board still needs `gpiomap=v1` for the kernel's pins, its console
included.

## Peripherals

- **Console:** UART0 at `0x70005000`, a 16550 with 32-bit registers, 24 MHz.
  `arch_cpu_init()` sets the vendor's CPU PLL and UART divider.
- **Timer:** timer 1 at `0x7000B000`, counting down at the 69 MHz APB
  clock. **Reset:** the watchdog.
- **Ethernet:** a DesignWare GMAC at `0x6000E000` with the SoC's own
  10/100 PHY.
  - The PHY's MII registers are memory mapped at `0x60022000 + 4n`. The
    board registers them as the MDIO bus, PHY address 0.
  - `gk_ephy_init()` does the vendor's PHY clock (audio PLL, out on a pin),
    analog trim and MAC/PHY mux.
  - External-PHY boards (`phytype=1/2`) are not handled.
- **SD:** for recovery, the only way back for a camera without Ethernet
  (`common/openipc.c`: `script.txt`, or uImage-wrapped `*.img` written at
  their load address). `arch/arm/mach-gk710x/sdhci.c`:
  - GK7101/GK7102: a standard SDHCI at `0x60002000`;
  - GK710xS: at `0x90000000` in the vendor's halfword layout, so every
    access goes through a table of where each SDHCI register and bit
    sits, taken from what the S HAL does;
  - the base clock comes from the RCT SD PLL and scaler.

  U-Boot sets the map's SD pins and SD power pin. MMC, FAT and LTO
  together still fit the 256 KiB boot partition.
- **SPI NAND:** not supported. OpenIPC's GK7102 firmware is NOR only.

## The GK710xS (GK7101S, GK7102S, GK7102C)

`CONFIG_GK710X_S` (selected by `TARGET_GK7101S`/`GK7102S`) switches to the S
die. Run under Unicorn, its HAL passes nearly every access through. The S
blocks sit at the vendor drivers' addresses (AHB `0x90000000`, APB
`0xA0000000`), in their register and bit layout. The UARTs and VICs are the
exceptions: the HAL reorders them as on the GK7101/GK7102, which leaves the
console the same 16550.

- **Map** (`include/mach/gk710x.h`):
  - timer 1: count at +0, reload at +0x30, control at +0xC with enable at
    bit 10;
  - watchdog: control/reload/restart at +0/+0x10/+0x14, 5 to reset;
  - DDR size word at `0x90002004`;
  - pad control: words counting down from GPIO 55, in the byte order of
    `gk7101s_gpio.c`;
  - `IOCTRL_MISC2` = 0x12.
- **GMAC:** the same DesignWare core with its registers in another order.
  `drivers/net/designware.h` has the S layout under `CONFIG_GK710X_S`.
- **Clocks:** the S U-Boot leaves the CPU PLL to the boot header.
- **Watchdog:** the GK7102C header starts it (about 10 s), and
  `arch_cpu_init()` stops it.
- **Boot headers:**
  - `gk7102s.rvs` is the GK7102C camera's (version word `0x304308EF`;
    clocks, UART and watchdog set-up, then the SDK's S DDR sequence with
    three values changed);
  - `gk7101s.rvs` is the SDK's GK7101S build's.

  The script takes the version and DDR test words, and `delay:` entries,
  from the `.rvs`.
- **Kernel:** the S HAL (`hal_data_s.h`, 20160804), the same U2K words, and
  the S `gpio_cfg_t`, which has two SD1 pins before `soc_type`.
- **GPIO maps:**
  - The S SDK boards split into the same `v2`/`v1` layouts, with S
    pin-function numbers.
  - `c` is the GK7102C board's map, the `gk7102s` default. Its vendor
    U-Boot hands pins 0-32 to the kernel as function IDs of its own SDK.
    Those were read at its prompt in qemu (top 64 KiB of DDR), named
    through the `char[20]` table in its kernel, and converted to the S
    types of the same functions.
  - The GK7102C has no GPIO 48, so the `c` map sets no PHY clock pin.
- **qemu-hisilicon:** machines `gk7101s` and `gk7102s`. The GK7102C dump
  boots its own U-Boot and kernel there, and so does this U-Boot, to the
  OpenIPC `gk7102s` login.

## Build

```sh
bash build.sh               # gk7101 gk7102 gk7101s gk7102s; continues past failures, exits non-zero if any failed
bash build.sh gk7102        # one or more SoCs (CROSS_COMPILE defaults to arm-linux-gnueabi-)
```

- The output is `output/u-boot-<soc>-nor.bin`, built out of tree in
  `output/build-<soc>-nor/`.
- `.config` is `openipc/openipc_config`, then `openipc/<soc>_config`, then
  `olddefconfig`.
- There are no `configs/*_defconfig` for these targets.
- There is no Thumb-2 on ARM1176, so the image is ~237 KiB.
  `BOARD_SIZE_LIMIT` keeps header + image under the 256 KiB boot
  partition. Check the size after enabling anything.

## Verification

The emulator is widgetii/qemu-hisilicon, machines `gk7101` and `gk7102`
(`docs/goke-gk710x.md` there). `-M gk7102,flash-file=<image>` does the boot
ROM's job from the header, so it boots exactly the flashed bytes: a
programmer image (the whole file word-swapped, see "Byte order").

- Guest `reset` re-enters the U-Boot qemu loaded at start-up, not what is in
  flash now. To check a newly written bootloader, start qemu again on the
  same flash file.

- **CI smoke:** two boots of an 8 MiB image holding only U-Boot. The second
  must load the environment the first saved.
- **Checks to run by hand:**
  - A full 8 MiB image reaches `login:`. It has U-Boot at 0, `uImage` at
    0x50000 and rootfs at 0x250000, from OpenIPC/firmware `latest`
    `openipc.gk7102-nor-lite.tgz` (gk7101 boots the same).
  - The kernel log shows `hal version = 20160913`, BSB/DSP/USR inside DDR,
    and `[BOOT VERSION] GK7102 openipc-v2`.
  - `sf erase/write/read` + `cmp.b` with an unaligned offset and length.
  - `saveenv` + `reset`; `fw_printenv` from Linux.
  - TFTP recovery from a flash holding only U-Boot
    (`-nic user,net=192.168.1.0/24,host=192.168.1.107,tftp=<dir>`).
  - The boot limit: two `reset`s, then `altbootcmd` boots with `failsafe`.
- **What qemu does not check:**
  - DDR timing (the header is the vendor's, so this is low risk);
  - PLL and clock values;
  - pad control;
  - the PHY's analog trim and real link.

  None of this has run on silicon yet.

## Things to keep

- `mem=` stays the first kernel argument, as on the other OpenIPC targets.
  `osmem`/`bsbsize` must leave room for the DSP:
  - GK7102: 36M + 2M of 64 MiB;
  - GK7101: 50M + 4M of 128 MiB.
- The MTD name is `gk_flash`, the vendor kernel driver's (`OPENIPC_SFC`
  in `gk710x.h`). The console is `ttySGK0`.
- The boot counter is the last page of the DDR (`0xC3FFF000` on 64 MiB,
  `0xC7FFF000` on 128 MiB), in the top 64 KiB the kernel keeps past the
  DSP for the GPIO map, which uses only its first KiB. Linux never maps
  it as RAM, and no vendor module touches it (the PPM below the kernel is
  `hal.ko`'s and `media.ko`'s DSP memory). `bootm` appends
  `bootcount=0x<addr>` for openipc-failsafe's `bootcount-clear`
  (`mach-gk710x/soc.c`). The 3.4 kernels have no pstore ramoops, so no
  ramoops area is kept.

## Conventions

- One topic per commit, `<area>: <what changed>` (`gk710x:`, `gk_sflash:`,
  `openipc:`, `net:`, `ci:`).
- Commit bodies say what was verified, and where: the qemu machine, or a
  board.

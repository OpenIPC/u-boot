# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this branch is

`openipc-fullhan` is OpenIPC's U-Boot for Fullhan's IP camera SoCs. The
tree is **mainline U-Boot v2022.10**, the same release as
`openipc-hisilicon`, `openipc-xm` and `openipc-gk710x`, plus:

- the OpenIPC boot layer, which is not on this branch: `build.sh` lays
  `shared/` from the `openipc` branch over the tree (`common/openipc.c`,
  `include/openipc.h`, `include/configs/openipc-common.h`,
  `openipc/common.config`, all in `.gitignore`), and Fullhan's parameters
  for it are in `include/configs/fullhan.h`;
- the Fullhan support, written from the vendor SDKs' U-Boots (2010.06) and
  kernels (3.0.8 and 4.9.129), and from camera flash dumps.

No vendor driver or first stage comes along. Only the DDR scripts of the
boot header are carried, as data (see "Boot").

CI and user docs live on the `openipc` branch:

- `.github/workflows/ci.yml` only calls `build-fullhan.yml@openipc`.
- `git show origin/openipc:CLAUDE.md` covers the workflow invariants.
- `git show origin/openipc:shared/README.md` covers the OpenIPC layer: its
  two rules, the default environment, what a family's branch keeps. A
  change to it is made there, once, for every family.

Adding or dropping a SoC needs both branches:

- here: `build.sh` (`build_soc`, `ALL_SOCS`), `openipc/<soc>_config` and
  the table in `README.md`;
- there: `build-fullhan.yml`'s matrices and the README.

## SPI NOR parts not in the table

`drivers/mtd/spi/spi-nor-core.c` (`CONFIG_OPENIPC`): a JEDEC ID that
`spi-nor-ids.c` (or its vendor options) does not list gets a generic entry,
`jedec-<id>`, sized by its SFDP (`SPI_FLASH_SFDP_SUPPORT`; density accepted
when a power of two from 64 KiB to 256 MiB), else by the ID's capacity byte
(0x14-0x1c: 2^n, 0x20-0x22: 64-256 MiB), with 64 KiB sectors and 4 KiB
erase; neither, and the probe fails. Its read width is decided as for
any other part. `spi-nor-tiny.c` (an SPL that loads from NOR) takes any ID, sized
by the capacity byte up to 16 MiB. The same change is on openipc-rockchip.
The V200/V210 builds leave SFDP off (no room): there an unknown part is
sized by its capacity byte only.

## Flash clock, read width and write protection

`drivers/mtd/spi/spi-nor-core.c`, with the shared layer's
`OPENIPC_FLASH_READ_HZ` (50 MHz), `OPENIPC_FLASH_WRITE_HZ` (25 MHz) and
`OPENIPC_FLASH_WIDTH` (1): reads use FAST READ (0x0B) where the controller
can, plain READ at most 33 MHz, everything else the write clock, one data
line; the clock the probe was given (device tree or `sf probe`) stays the
ceiling. At probe `spi_nor_openipc_unlock()` clears write protection by
the shared rule (`include/openipc-spinor.h`, OpenIPC/u-boot#403): 0x98
and SR3 WPS where the part has them, SR1 SRP0/SEC/TB/BP, SR2 CMP/SRP1 (with
0x31 when the two-byte WRSR leaves them), QE kept, and a warning when any
stays set (WP# held low). The code is openipc-rockchip's.

`fh_spi` sets BAUDR from the slave's clock at every claim, so the caps
and an `sf probe 0 <hz>` above them take effect. No room on V200 for
rockchip's `SF: Detected` suffix (width, opcode, clocks): it is left out.

## Targets

| Image (`<soc>`) | Target | Generation | CPU | DDR |
| --- | --- | --- | --- | --- |
| `fh8852v200`, `fh8852v210` | `TARGET_FH8852V200` | FH885xV200 | ARM1176 | 64 MiB |
| `fh8856v200`, `fh8856v210` | `TARGET_FH8856V200` | FH885xV200 | ARM1176 | 128 MiB |
| `fh8858v200`, `fh8858v210` | `TARGET_FH8858V200` | FH885xV200 | ARM1176 | up to 256 MiB |
| `fh8652`, `fh8656`, `fh8658` | `TARGET_FH8652/6/8` | FH865x | Cortex-A7 | 64 / 128 / up to 256 MiB |
| `fh8852v201` | `TARGET_FH8852V201` | FH8852V201 | Cortex-A7 | 64 MiB |
| `fh8626v200` | `TARGET_FH8626V200` | FH8852V201 | Cortex-A7 | 64 MiB |
| `fh8852v100`, `fh8856v100` | `TARGET_FH8852V100/FH8856V100` | FH885x V100 | ARM1176 | 64 / 128 MiB |
| `fh8626v100` | `TARGET_FH8626V100` | FH8626V100 | ARM1176 | 64 MiB |
| `fh8833v100` | `TARGET_FH8632` | FH8632 (kernel name FH8833) | ARM1176 | 64 MiB |
| `fy01` | `TARGET_FY01` | Molchip FY01 (MC6630, MC6830) | 2 x Cortex-A7 | 256 / 512 MiB |

The names are OpenIPC/firmware's where it has the SoC (`fh8833v100`,
`fh885{2,6}v100`, `fh885{2,6,8}v2{0,1}0`). The V210 parts are the V200
die with another package ID; their vendor U-Boot is the V200 one.

The FH8852V201 is neither an FH885xV200 nor an FH865x: it is the FH8636 /
FH8626V200 die (PMU ID `0x20102801`), a Cortex-A7 with a clock tree, pads
and an Ethernet PHY of its own, and V200's image does not run on it. No SDK
has it; the support is from two cameras' flash dumps.

The FH8626V200 shares all of that but its DDR script, which has the same
package ID (`0x78503`) and other timings, the chip info word (PMU 0x33C,
`0x20003`) and pads 29 and 30, which its vendor U-Boot gives to the flash's
D2 and D3. Its vendor ramboot also writes PMU 0x364, clears bits 4 and 6 of
PMU 0x5C and sets bit 26 of the MIPI D-PHY's `0xF17000D4`, which its vendor
kernel clears again: with the bit set the receiver gets nothing from the
sensor. `fullhan-spl` clears it instead.

`dram_init()` sizes the DDR by probing up to `CONFIG_FH_DDR_MAX`.

## Relationship to mainline

```sh
git diff --stat v2022.10 HEAD                  # the whole delta, small
git diff --diff-filter=M v2022.10 HEAD         # the mainline files we patched
```

**Added**

| Area | Location |
| --- | --- |
| SoC: clocks, timer, watchdog, reset, DRAM size, GPIO, PHY-mode tag | `arch/arm/mach-fullhan/` (`ARCH_FULLHAN`; generation symbols `FULLHAN_V200`, `FULLHAN_V201`, `FULLHAN_865X`, `FULLHAN_V100`, `FULLHAN_8626`, `FULLHAN_8632`; register map in `include/mach/fullhan.h`) |
| Board: pads, Ethernet PHY set-up, SD0, `misc_init_r` → `openipc_helper()` | `board/fullhan/fullhan/` |
| Memory map, console, timer, the OpenIPC layer's parameters | `include/configs/fullhan.h`, ending in `#include "openipc-common.h"` |
| Flash controller (SPI0, a DesignWare SSI with a GPIO chip select), non-DM | `drivers/spi/fh_spi.c` (`FH_SPI`), under the legacy `spi_xfer()` API: the mainline spi-nor layer drives the flash |
| OpenIPC boot layer | laid over the tree by `build.sh` from `shared/` on the `openipc` branch; `misc_init_r()` calls its `openipc_helper()` |
| Boot header data, image tool, the build | `openipc/`, `build.sh` |

**Patched mainline files**, each small:

- `arch/arm/{Kconfig,Makefile}`: the `ARCH_FULLHAN` hook.
- `common/{Kconfig,Makefile}`: `OPENIPC`, `PRODUCT_SOC`, `PRODUCT_SOCMODEL`.
- `drivers/spi/{Kconfig,Makefile}`: `FH_SPI`.
- `drivers/mtd/spi/{Kconfig,spi-nor-ids.c}`: `SPI_FLASH_BOYA`, the Boya
  BY25Qxx parts. Fullhan cameras ship BY25Q64AS, which mainline does not
  know (the vendor U-Boots take any JEDEC ID).
- `drivers/net/Kconfig`: `NETDEVICES` selects `DM_ETH` only when `DM` is on.
- `drivers/net/designware.c`, `include/netdev.h`: no network rather than a
  crash without a PHY (as on `openipc-gk710x`), and a weak
  `designware_board_adjust_link()` called with the negotiated link: the
  Fullhan MAC's 10/100 clock is PMU `SYS_CTRL` bit 24, outside the MAC.

The console (NS16550, 32-bit registers), the timer (`lib/time.c` over timer
0's down-counter at 1 MHz), Ethernet (DesignWare, normal descriptors) and
SD (DesignWare MMC with its IDMAC, `add_dwmci()`) are mainline drivers.

## Boot

The mask ROM reads the header at flash 0: `2BL*OABD`, then 64-byte records
from 0x100, DDR-script records first, then images. Each record has a name,
four words (+0x10 package ID, +0x14 compression, +0x18 unpadded size),
size, flash offset, load, entry, type and `~crc32` of the data.

1. The ROM runs the DDR script (16-byte `{addr, value, arg, op}` entries
   for the PMU PLLs and the DDR controller) whose package ID matches the
   chip's.
2. It loads and starts the type-0x10 image:
   - **U-Boot itself**, at `0xA0800000` (`SYS_TEXT_BASE`), on FH885xV200,
     FH8626V100 and FH8632. FH8632's SDK image has an SPL there, which
     loaded U-Boot from 0x50000 -- past the OpenIPC environment -- so this
     tree has the ROM load U-Boot as FH885x V100/FH8626V100 cameras do;
   - **our own first stage** in SRAM, `openipc/fullhan-spl`, below, on
     FH865x, FH885x V100, FH8852V201 and FH8626V200. It loads the
     **type-0x11** U-Boot from wherever the header says;
3. DDR is up before U-Boot runs: no SPL of U-Boot's, an empty `lowlevel_init`.

`openipc/fullhan-spl` (C, 2.4 to 4.4 KB; `build.sh` builds it for a `.boot`
whose stage says `file=fullhan-spl`) does what the vendor ramboots do on the
way from NOR, written from their disassembly. On every chip: PMU 0x234 bit 0,
SPI0, the type-0x11 record, its CRC, r1 = 9999, r2 = 0xA0000100. The PMU words
are behind 0x32C. Per chip:

- **FH8852V201, FH8626V200:** 0x340 the PHY's trim (eFuse bytes 61, 62), 0x344
  the temperature sensor's (byte 60, times 16), 0x33C the chip (package 0/1:
  0x200003, FH8852V202; else 3, or 0x10003, FH8636, on package 3 without a
  trim) and 0x334 the DDR size (package 0/1: 128 MiB, else 64).
- **FH865x:** 0x340 and 0x364 from eFuse byte 62 (bits 4:0 and 7:5), 0x344 and
  0x348 bytes 60 and 61, 0x334 the DDR size; SD0's pads as GPIO 19-23, low. The
  ROM has run and trained the package's type-0x43 script; on FH8656 the read
  strobe delays (DDRC 0x214, 0x294) then move 6 steps down. On FH8658 (external
  DDR3) the controller's self-test over 2^29 to 2^26 bytes sizes the DDR, the
  controller is reset, the 0x1453 (4 Gbit), 0x1253 (2 Gbit) or 0x1153 (1 Gbit)
  script run and trained, and the delays moved 14 down. A size without a script
  keeps what the ROM set up. A bad U-Boot falls back to a type-0x91 record, if
  the header has one; `fullhan-image.py` writes none.
- **FH885x V100:** the ROM has run no script (an "adaptive DDR" header, one
  image for the FH8852 and FH8856). PLL0 and PLL1, the package's type-0x43
  script, the self-test over the record's `w38` (log2 of the DDR size), and the
  training: each lane's strobe delay, then its data delay, to the middle of the
  first window of more than 10 passes. FH8852 cameras seen in the field boot
  without a first stage, from a type-0x23 script the ROM runs.

Of its own it has a banner, a DDR test, a CRC check on V100 too, and a slower
third try. Left out: NAND, eMMC, secure boot, compressed images, starting a
kernel or an RTOS directly, and on V100 the flash's quad-enable bit, which the
vendor's stage set at every boot with a write that also cleared the block
protection: U-Boot and the kernel read over one line. The package ID is
compared by its low 16 bits (an FH8626V200 reads 0x8503 for 0x78503).

The FH885xV200 cameras' own images put a vendor ramboot (type 0x10) before
U-Boot, as FH865x does; this tree's V200 image, from the SDK's, has none.
That ramboot fills PMU words the 4.9 kernel reads, each written only while
its bit is set in PMU 0x32C: 0x334 the DDR size in Mbit (bit 1), 0x33C the
chip info `fh_chipid` matches on (bit 3: the package ID's low nibble gives
FH8852/56/58 and the V201 parts, and a ROM word at 0xBFF4 gives V210), and
from eFuse bytes 60-62 0x340 the internal PHY's trim (bit 4), 0x344/0x348
the temperature sensor's calibration (bits 5, 6) and 0x364 (bit 13).
Without them the kernel prints "unknown chip" and 0 Mbit, and OpenIPC's
`load_fullhan` sizes the media pool for 64 MB (OpenIPC/u-boot#337).
`board_init()` fills each one the same way when it reads 0, on V200 and on
FH865x, where the ramboot fills all but 0x33C and keeps them. On FH8858 the
camera's ramboot also probes the external DDR3's size; with no ramboot that
is the ROM's type-0x43 script alone, not checked on an FH8858.

**FY01** (Molchip) shares none of this. Its ROM reads `PERF`, an address
and a length at flash 0 and copies that much to SRAM (`0x38B00000`, 32 KiB
at most). That is `board/fullhan/fy01boot`: PLLs, DDR training with the
SDK's PHY firmware (`ddr.fw`, or ours, below), then U-Boot from flash `0x8000` to
`0x81600000`. One image serves the MC6630 and the MC6830, whose DDR tables
are the same. `fy01-image.py` lays it out. The board is `board/fullhan/fy01`,
the memory map `include/configs/fy01.h`, the device tree
`arch/arm/dts/fy01-openipc.dts`; Ethernet, USB and the flash use the driver
model, unlike the cameras'.

- `fy01-image.py` writes U-Boot's length into the first stage, after the mark
  `UBOOTLEN`: a first stage alone, without it, stops. On NAND the 640 KiB for
  U-Boot leave room for bad blocks; with too many it stops as well.
- The ROM's header also holds the NAND page layout and a BCH code of the first
  512 bytes, on NOR too, as the SDK's `mc-image-builder` writes them. What the
  ROM does with them is not known.
- The DDR set-up is for one DDR3-1866 chip, 512 MiB at most. The SDK has other
  tables for DDR3-1600 and, not in our copy, for 1 GiB on two chips.
- The first stage leaves the RGMII pads on another function; the Ethernet
  driver switches them when `phy-mode` is `rgmii`. Not tried on such a board.
- `timer_init()` measures the generic timer, which counts the CPU's clock,
  and leaves its rate in CNTFRQ: the kernel's device tree names none.
- The kernel's command line comes from the ATAGs at `bi_boot_params`, for
  the device tree is appended to the zImage.
- `fy01_config` is the board's, `fy01-nor_config` and `fy01-nand_config` the
  flash's. One controller drives either flash: `drivers/spi/fy01_sfc.c` the
  NOR, `drivers/mtd/nand/raw/fy01_nand.c` the NAND, with the controller's ECC
  (8 bits in 1 KiB, the ROM's layout) and the chip's own off, so it is not
  mainline's `spi-nand`. The parts are `openipc-spinand.h`'s with 2 KiB
  pages, or any other whose ONFI parameter page says so; two-plane ones take
  the plane in the column. The first stage finds the planes the same way. The ROM reads U-Boot's
  image from NAND the same way, so a programmer must write the spare area too:
  a dump of a page has ECC in bytes 18 to 31 and 50 to 63.
- `ddr.fw` is a program for the Cortex-M0 in the PHY. `fy01boot/ddrfw` is the
  same training from source: `FY01_DDRFW=source ./build.sh fy01` puts it in.
  **It has not trained a real DDR**, so the SDK's stays the default. `make -C
  board/fullhan/fy01boot check O=<dir> CROSS_COMPILE=...` runs both on an
  emulated Cortex-M0 and compares every register access. The low byte of the
  status the first stage prints tells them apart: `b4` the SDK's, `01` ours.
- qemu-bench's `fy01` machine runs the first stage, but its DDR needs no
  training: **the DDR set-up has not run on silicon**.

`openipc/<generation>.boot` holds, as text, the header of a camera's flash
or SDK image (`fullhan-image.py extract` wrote them; the comment at the top
of each says which): the root header, every DDR script entry by entry, the
image records' fields.

`fullhan-image.py` lays the boot partition out again: header at 0, then
each script, the first stage and U-Boot at 4 KiB boundaries from 0x1000, with
sizes and CRCs recomputed. Every DDR script record rebuilds to its
vendor CRC. The image must end before the environment at 0x40000; the
tool refuses one that does not, and says how much room is left:

| Generation | U-Boot at | Room for u-boot.bin |
| --- | --- | --- |
| FH885xV200 (7 DDR scripts) | 0xA000 | 216 KiB |
| FH865x (6 scripts, fullhan-spl) | 0xE000 | 200 KiB (Thumb-2) |
| FH8852V201 (3 scripts, fullhan-spl) | 0x6000 | 232 KiB (Thumb-2) |
| FH8626V200 (1 script, fullhan-spl) | 0x4000 | 240 KiB (Thumb-2) |
| FH885x V100 (2 scripts, fullhan-spl) | 0x4000 | 240 KiB |
| FH8626V100, FH8632 (1 script) | 0x2000 | 248 KiB |

**V200 is the tight one** (1 KiB to spare on ARM1176 with LTO and GCC 15,
with `REGEX`, the SFDP parser and the ISSI table off: ISSI parts take the
generic entry).
Check the build's "bytes to spare" after enabling anything, and after a
change to `shared/`.

The images are in CPU order: they go to flash as they are, with a
programmer, `sf write` or SD/TFTP recovery (`ubwrite`).

## Peripherals

- **Console:** UART0 at `0xF0700000`, DesignWare 16550 with 32-bit
  registers; 16.67 MHz (30 MHz on FH8632) from the PMU divider
  `arch_cpu_init()` sets as the vendor `clock_init()` does.
- **Timer:** channel 0 of the DW APB timers at `0xF0C00000`, free running,
  counting down at 1 MHz. **Reset:** PMU `SWRST_MAIN` bit 31 (`0xF0000040`,
  `0xF000004C` on FH8626V100).
- **Watchdog:** off at boot. If something started it, it is given its
  longest period, as the vendor U-Boots do; nothing feeds it.
- **Flash:** SPI0 (`0xF0500000`; `0xF0E00000` on FH8626V100), mode 3, one
  cycle of RX sample delay, full-duplex PIO in FIFO-sized chunks. The chip
  select is a GPIO -- 6 on V200/FH865x, 54 before -- with SER set too (the
  SSI does not clock without it); the pad is muxed to GPIO. The SPIC
  registers are set as the vendor's `spic_wire_init()` leaves them.
- **Ethernet:** the GMAC at `0xE0600000` is a DesignWare MAC with normal
  descriptors, DMA at +0x1000, on RMII. `fh_phy_setup()` does what the
  vendor drivers do before their PHY code, over raw MDIO:
  - V200 / FH865x: an RMII PHY on the MAC pads, or the SoC's own 10/100
    PHY (`0x00441400`). As the vendor's `auto_find_phy()` does, the
    external one is tried first: pads 20-29 in their RMII functions (REF_CLK
    drives the 50 MHz out), the internal PHY off, the PHY reset (GPIO 29,
    pad 64) pulsed with RXDV (pad 27) strapped low through GPIO 54. If
    nothing answers on MDIO, the pads go back as they were and the internal
    PHY is selected, clocked, reset, given its eFuse trim (PMU 0x340) and
    the vendor's register writes. Any PHY that answers is taken (an ID
    with an all-ones half is the bus floating, not a PHY) -- the
    vendor U-Boots take only IP101G, RTL8201 and the internal one, so an
    FH8852V200 camera with a JL1101 has no network in its own U-Boot. QEMU
    has an IP101G, so only the external path runs there;
  - FH8852V201: only the SoC's own PHY (`0x46480000`), on MII; no RMII pads.
    Its analogue registers are at `0xF1800000`. `fh_phy_setup()` makes the
    vendor U-Boot's writes in its order, with the trim of PMU 0x340 that
    fullhan-spl fills. QEMU has only a register file there and answers MDIO
    with an IP101G;
  - V100 / FH8626V100 / FH8632: an IP101G or RTL8201 on the pads. RXDV is a
    strap held low through GPIO 41 while the PHY's reset GPIO (11; 2 on
    FH8632) is pulsed; then `SYS_CTRL |= 0x07000000` and the MAC reset; the
    PHY's RMII set-up registers. FH8632 feeds the PHY its 50 MHz from
    AC_MCLK (pad 59).
  The pads are written field by field, as each vendor pinctrl does: the
  V100 / FH8626V100 one never sets output enable, so it is kept.
- **SD:** SD0 (`0xE2000000`) for recovery, 50 MHz source, the vendor's
  clock phase; power is GPIO 5, low on, before V200. FH8632's package has
  only D0/D1 bonded: 1-bit.

## Hand-off to the kernel

All the vendor kernels are ATAG board-file kernels for machine **9999**
(`CONFIG_MACH_TYPE`), loaded at `0xA0008000`, ATAGs at `0xA0000100`.

- FH885x V100, FH8626V100, FH8632 (3.0.8) also get the vendor's
  `ATAG_PHYMODE` (`0x41000601`, 4 = RMII; `setup_board_tags()` in
  `soc.c`). Without it the V100 kernels' fh_gmac runs MII.
- FH8632's kernel takes its clocksource from the PTS counter in the PAE
  block and never enables that clock: `arch_cpu_init()` leaves every
  FH8632 clock ungated, as the vendor's PHY reset did.
- The kernels redo their own pins and clocks.
- `mem=`: 32M on V200 / FH865x / FH8852V201 and 29M on V100 / FH8632, where OpenIPC's
  `load_fullhan` and the SDKs put the media pool. 64M on FH8626V100,
  whose 4.19 kernel takes its device tree appended to the uImage and
  reserves its own media and ARC memory.
- MTD id: `spi0.0` (4.9 spi-nor) on V200 / FH865x / FH8852V201, `spi_flash` (3.0.8
  m25p80) before. Console `ttyS0`.

## Build

```sh
bash build.sh                 # every SoC; continues past failures, exits non-zero if any failed
bash build.sh fh8852v200      # one or more SoCs (CROSS_COMPILE defaults to arm-linux-gnueabi-)
```

- The output is `output/u-boot-<soc>-nor.bin`, built out of tree in
  `output/build-<soc>-nor/`.
- `.config` is `openipc/openipc_config`, then `openipc/<soc>_config`, then
  the shared layer's `openipc/common.config`, then `olddefconfig`. There
  are no `configs/*_defconfig` for these targets.
- `OPENIPC_SHARED_REF` builds with another revision of `shared/`,
  `OPENIPC_SHARED` with a local checkout's `shared/`.
- FH865x, FH8852V201 and FH8626V200 build Thumb-2 (`SYS_THUMB_BUILD`); the ARM1176 parts cannot.

## Verification

The emulator is widgetii/qemu-hisilicon (qemu-bench), machines
`fh8852v200`, `fh8852v201`, `fh8626v200`, `fh8856v200`, `fh8858v200`, `fh8652`, `fh8656`, `fh8658`,
`fh8852v100`, `fh8856v100`, `fh8626v100`, `fh8632` (`docs/fullhan.md`
there). `-M <machine>,flash-file=<image>` does the boot ROM's job from the
header; where a ramboot is the type-0x10 image it loads the type-0x11
U-Boot itself (QEMU's DDR needs no training), so **the first stages do not
run under QEMU** unless put there: `fullhan-spl` was, with `-device loader`
and a decoy type-0x12 record that keeps QEMU from loading U-Boot itself. It
loads U-Boot from the flash, refuses one with a bad CRC, and its PMU writes
are the vendor ramboot's, value by value, with a blank eFuse. On FH865x and
V100 it and the vendor's ramboot (in the history, 9bb607f1) were run side by
side under Unicorn: the same DDR controller and PMU writes in the same order,
UART0's and SPI0's set-up aside, for every package the headers list, three
flash makers and non-zero eFuse bytes.

- **CI smoke:** two boots of an 8 MiB image holding only U-Boot, on every
  machine. The second must load the environment the first saved.
- **Checked by hand under QEMU:**
  - OpenIPC `fh8852v200` and `fh8852v100` lite (uImage at 0x50000, rootfs
    at 0x250000) reach `login:` with a DHCP lease;
  - the FH8626V100 and FH8652 cameras' own kernels and rootfs, and the
    FH8632 SDK's uImage with its initrd, boot to their shells;
  - TFTP, `sf erase/write/read` + `cmp.b` at an unaligned offset and
    length, `fatload` from an SD card (1-bit on FH8632);
  - TFTP recovery from a flash holding only U-Boot, to `login:`;
  - `fw_printenv` / `fw_setenv` from Linux (`/dev/mtd1 0x0 0x10000
    0x10000`);
  - the boot counter: the kernel gets `bootcount=0x<addr>`; the word
    still holds the count after majestic has run, counts across warm
    resets, and a 0 written to it from outside while Linux runs (as
    `bootcount-clear` does) starts the next boot's count from 1;
  - the boot limit: two `reset`s, then `altbootcmd` looks for
    `recovery-<mac>.scr` and `recovery-<soc>.scr` on the server, its
    output on the network console as well, and boots with `failsafe`.
- **The PMU words:** qemu-bench presets 0x334 and 0x33C and has no 0x32C
  write strobe, so a stock run cannot show them. With the presets off,
  writes taken only under their strobe and the eFuse given bytes 60-62,
  U-Boot leaves the vendor ramboot's values (fh8856v200 with package ID
  0x7850b: 0x400 and 0x100001), and the kernel finds its chip on
  fh8852v200, fh8856v200 and fh8652, where the old U-Boot had it "UNKNOWN".
- **Not checked by QEMU, and not on silicon yet:**
  - fullhan-spl (only fh8852v201's has started on a camera), with it the DDR
    set-up of V100 and FH8658, and the FH8632 ROM loading U-Boot directly
    (its SDK always went through the SPL);
  - DDR scripts (vendor data, low risk), PLLs and dividers, pad values;
  - the internal PHY's training and the external PHYs' set-up;
  - SD clock phase and timing.

## Things to keep

- `mem=` stays the first kernel argument, as on the other OpenIPC targets.
- The boot counter is one DRAM word that U-Boot counts in and the
  firmware's `bootcount-clear` zeroes through `/dev/mem` once the camera is
  up. These kernels have no device tree to name it, so U-Boot appends
  `bootcount=0x<addr>` (`${bcargs}`, set at every boot and not saved) to
  the bootargs, and `fh_bootcount_addr()` (`board/fullhan/fullhan/fullhan.c`)
  puts the word where nothing else is, by OpenIPC's `load_fullhan` and the
  ARC firmwares:
  - V200, FH865x and FH8852V201: DDR top - 1 MiB + 256 KiB (`0xA3F40000` on 64 MB).
    The media pool ends 1 MiB short of the top whatever `mem=` is (on
    FH865x since OpenIPC/firmware#3159); the ARC's firmware (loaded at `0xBFF80000`, the
    DDR's alias), its sysinfo and audio buffers are in the top 512 KiB, and
    the firmware refers to nothing in the half megabyte between;
  - V100, FH8632: DDR top - 2 MiB + 512 KiB (`0xA3E80000`). The ARC has the
    top 2 MiB: its 64 KiB ring at the bottom, its code in the top MiB and
    64 KiB of its own just below that (`{0xA7EF0000, 0x10000}` at the end
    of `rtthread_arc_FH8852.bin`);
  - FH8626V100: `0xA1C20000`, below its media pool, reserved by its device
    tree as `bootcount@a1c20000`; nothing is passed.

  U-Boot keeps itself out of the top 2 MiB (`board_get_usable_ram_top()`):
  relocated there, its heap would wipe the word before `autoboot` reads it.
  The firmware clears the word with `openipc-failsafe`, which every
  Fullhan image has from OpenIPC/firmware#3159.
- The environment is at 0x40000, 64 KiB, as in the vendor layout and
  OpenIPC/firmware's `fw_env.config`.

## Conventions

- One topic per commit, `<area>: <what changed>` (`fullhan:`, `fh_spi:`,
  `openipc:`, `net:`, `ci:`).
- Commit bodies say what was verified, and where: the QEMU machine, or a
  board.

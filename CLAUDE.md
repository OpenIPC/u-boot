# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this branch is

OpenIPC's U-Boot for Rockchip's NVR-class SoCs, the RK3588 and RK3568, for
OpenIPC's NVR software (vigil). Unlike every other `openipc-*` branch,
which are mainline v2022.10, the tree is **mainline v2026.10**, plus:

- the OpenIPC boot layer, which is not in this tree: `build.sh` lays
  `shared/` from the `openipc` branch over it before building
  (`common/openipc.c`, `include/openipc.h`, the default environment in
  `include/configs/openipc-common.h` and `openipc/common.config`, appended
  last; `OPENIPC_SHARED_REF` names another revision, `OPENIPC_SHARED` a
  local `shared/` to take instead). Edit it there, not here; it builds on
  both v2022.10 and this release. `include/configs/openipc_rk35xx.h`
  holds its parameters (`OPENIPC_VENDOR`, the eMMC/SD layout, the console);
- the RK3568 VOP2 and HDMI series under review on the U-Boot list (Dang
  Huynh's "Rockchip VOP2 support", reposted with fixes by Daniel Golle in
  July 2026, patchwork series 514476), as its authors' commits;
- the RK3588 display: `drivers/video/rockchip/rk3588_vop.c`,
  `rk3588_hdmi_qp.c` and `drivers/phy/rockchip/phy-rockchip-samsung-hdptx.c`,
  from Linux v6.18's VOP2, DW HDMI QP and HDPTX drivers;
- the boot logo, `cmd/rk_bootlogo.c`, `drivers/video/rockchip/rk_disp.c`,
  `rk_logo.c` (openipc-hisilicon's `hi_logo.c`);
- the targets: `build.sh`, `openipc/`, `include/configs/openipc_rk*.h`,
  `arch/arm/mach-rockchip/openipc.c`.

| SoC | Board (mainline defconfig) | Status |
| --- | --- | --- |
| RK3588 | Orange Pi 5 Plus (`orangepi-5-plus-rk3588_defconfig`) | builds; **not run** (no QEMU machine, no board flashed) |
| RK3568 | FriendlyElec NanoPi R5C (`nanopi-r5c-rk3568_defconfig`) | builds; **not run** |

### Why mainline v2026.10 and not v2022.10

v2022.10 has no RK3588 at all (it came in v2023.04) and the RK3568 only
as an EVB with early drivers, and no display for either. A
forward port would have meant bringing four years of mainline Rockchip
work into the old tree. v2026.10 has both SoCs, their boards and their
device trees (`dts/upstream`, Linux's), and the OpenIPC layer moves over
with renames only. What v2026.10 still lacks is the display: there is no
VOP2 or RK3588 HDMI in mainline U-Boot (the VOP2 series is not merged),
hence the drivers above.

## Build

```sh
./build.sh                  # rk3588 and rk3568 -> output/u-boot-<soc>-emmc.bin
./build.sh rk3588           # one SoC
./build.sh rk3588 ramboot   # output/u-boot-rk3588-usb471.bin, -usb472.bin
```

`build.sh` starts from the board's mainline defconfig, appends
`openipc/openipc_config`, `openipc/<soc>_config` (and
`openipc/ramboot_config`) and `CONFIG_PRODUCT_SOC`, runs `olddefconfig`
and builds with `BL31=` and `ROCKCHIP_TPL=` set to the rkbin blobs in
`openipc/`. The toolchain is `aarch64-linux-gnu-`; binman needs swig,
python3-dev and pyelftools. Mainline's `.gitignore` lists `build.sh`,
`*.bin` and `*.elf`: add such files with `git add -f`; `.gitattributes`
marks `*.elf` binary, or `* text eol=lf` would rewrite the BL31 ELFs.

### Blobs

Only two parts of the image are binary, both from rockchip-linux/rkbin at
3e288fe814e0 (`openipc/rkbin-LICENSE` allows redistribution):

- the DDR init (`rk3588_ddr_lp4_2112MHz_lp5_2400MHz_v1.24.bin`,
  `rk3568_ddr_1560MHz_v1.26.bin`): mainline has no DRAM driver for these;
- BL31 (`rk3588_bl31_v1.56.elf`, `rk3568_bl31_v1.46.elf`): upstream TF-A
  has both SoCs, but the vendor 6.1 kernel uses Rockchip's own SiP calls.

No OP-TEE.

### Image and layout

`output/u-boot-<soc>-emmc.bin` is written at 0 of the eMMC: 32 KiB of
zeros, the loader (ID block: DDR init and SPL) at 32 KiB, `u-boot.itb`
(BL31, U-Boot, its device tree) at 8 MiB. On an SD card it goes from
32 KiB on (`dd ... bs=512 skip=64 seek=64`), keeping the card's partition
table. `build.sh` refuses an image that reaches the environment.

`include/configs/openipc_rk35xx.h` is openipc-common.h's eMMC/SD medium
(as on the AX630C):

- eMMC (mmc 0, no partition table, `blkdevparts=` for the kernel):
  `16128k(boot),256k(env),32768k(kernel),-(rootfs)`; the kernel
  partition a uImage or FIT (`bootm`), the root ext4 on `mmcblk0p4`;
- SD card (mmc 1): the firmware's SD image, FAT p1 (from 16 MiB) with
  `Image` and the device tree (`booti`), ext4 p2;
- the environment at 0xfc0000 of the device U-Boot came from (mainline's
  `mmc_get_env_dev()`, from `/chosen/u-boot,spl-boot-device`);
- kernel at 0x02200000, device tree 0x0a100000, `baseaddr` 0x10000000;
  console `ttyFIQ0,1500000`; `osmem` all the DRAM banks U-Boot gives the
  kernel (`arch/arm/mach-rockchip/openipc.c`).

The Orange Pi 5 Plus's boot ROM tries the SPI NOR before the eMMC and
the card: a loader there wins. This U-Boot has no SPI flash support
(`openipc/rk3588_config`: no `ROCKCHIP_SFC`, `SPI_FLASH`, SPL SPI load or
SPI image): no OpenIPC target boots from it, and mainline's SFC stack
would read it in quad at 100 MHz.

## Boot logo

The HiSilicon NVRs' (`openipc-hisilicon`, CLAUDE.md "Boot logo"):

- `CMD_RK_BOOTLOGO` selects the shared layer's `OPENIPC_BOOTLOGO`, which
  keys the logo blocks of `openipc-common.h` and `openipc.c` (the same
  text on every branch);
- `preboot=run showlogo`, `showlogo=bootlogo`; `setenv showlogo true`
  turns it off; `$dispmode` picks the mode (720p60 by default: 720p60,
  720p50, 1080p60, 1080p50, 1280x1024, 1024x768, 1440x900);
- `bootlogo` draws the OpenIPC logo (outlines from
  `openipc/tools/logo/gen-logo.py ... rk`), `bootlogo <addr>` shows a BMP
  (gzip too) instead of a JPEG (no decoder here), `bootlogo off`.

How it is built:

- mainline's driver model video: `rk_disp.c` probes the VOP2 at the mode,
  which `rk_vop2.c` takes from `rk_disp_get_timing()` instead of the
  monitor's EDID; a mode change removes the video and display devices and
  probes them again. Nothing probes them earlier: `SYS_CONSOLE_IS_IN_ENV`.
- RK3588: Esmart0 on VP0 to HDMI0; the pixel clock is the HDPTX PHY's PLL
  (the PHY's clock child `hdmiphypll_clk0`, the name clk_rk3588.c knows),
  DW HDMI QP in HDMI mode with an AVI InfoFrame for CEA modes, DVI for VESA
  ones.
- RK3568: the series' VOP2 (Smart0 on VP0) and mainline's DW HDMI; its
  probe waits for hot-plug, so without a monitor bootlogo fails (bounded).
- Before Linux (`VIDEO_REMOVE`, `DM_FLAG_OS_PREPARE`): the window off, on
  RK3588 the HDMI PHY off and DCLK_VOPn back on the CRU's source.

## Verification

There is no RK3588 or RK3568 machine in QEMU (qemu-bench has RV11xx
only), so all of it is build-tested only; the logo's rasteriser has been
rendered on the host. To try it on a board without writing to it, RAM-boot
from maskrom mode, with no SD card or USB stick in the board:

```sh
./build.sh rk3588 ramboot
rkusbboot output/u-boot-rk3588-usb471.bin output/u-boot-rk3588-usb472.bin
#   or: rkflashtool l < ...usb471.bin; rkflashtool L < ...usb472.bin
```

That build keeps the environment off the board (`ENV_IS_NOWHERE` only, `arch/arm/mach-rockchip/openipc.c`).
Never flash a lab board.

## Boot counter and ramoops

`arch/arm/mach-rockchip/openipc.c`. The counter is the last page of
Linux's memory in the first DRAM bank, the one U-Boot runs in: `osmem`
counts every bank and may reach past 4 GiB, so the page is the top of
the first bank unless `osmem` ends lower. `board_get_usable_ram_top()`
(`sdram.c`) keeps U-Boot `OPENIPC_RK_KEEP_SIZE` (36 KiB,
`openipc_rk35xx.h`) below it. `ft_board_setup()` reserves the page in
the kernel's tree as `bootcount@<addr>`, **no-map**: the kernels have
`STRICT_DEVMEM`, which lets `devmem` (`bootcount-clear`) reach only
memory that is not System RAM, and arm64 has no lowmem to lose. The
tree's own ramoops (`ramoops@110000` on the RK3588) gets 4 KiB record,
console and pmsg; a tree with none gets 32 KiB below the counter. Built
only: qemu-bench has no RK35xx machine.

## Conventions

- Commit subjects `<area>: <what changed>`; bodies say why and what was
  checked (built, run where, or not run).
- The OpenIPC layer is `shared/` on the `openipc` branch: change it
  there, for every family, not in this tree.
- Keep `CMD_LOADB` (loady) on.

/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * OpenIPC on Rockchip's NVR-class SoCs, RK3588 and RK3568, booting from
 * the eMMC or an SD card: the per-SoC values of the OpenIPC environment
 * (include/configs/openipc-common.h). openipc_rk3588.h and
 * openipc_rk3568.h include mainline's <soc>_common.h, then this.
 *
 * Boot chain: boot ROM -> rkbin's DDR init and mainline's SPL (the
 * Rockchip loader at sector 64) -> u-boot.itb at 8 MiB (rkbin's BL31 and
 * U-Boot) -> Linux, Rockchip's vendor 6.1 kernel, from the card (FAT p1
 * Image and device tree, ext4 p2 root) else from the eMMC in OpenIPC's
 * layout.
 *
 * DRAM from 0: BL31 below 1 MiB, U-Boot at 2 MiB until it relocates to
 * the top of the first bank.
 */
#ifndef __OPENIPC_RK35XX_H
#define __OPENIPC_RK35XX_H

/* mainline's environment gives way to OpenIPC's */
#undef CFG_EXTRA_ENV_SETTINGS

/* Where images are loaded: past the kernel's and the device tree's room */
#define OPENIPC_BASEADDR		0x10000000
/* The arm64 Image (booti; a uImage's load address too, firmware's
 * post-image-arm64-uimage.sh) and its device tree */
#define OPENIPC_KERNEL_ADDR		0x02200000
#define OPENIPC_FDT_ADDR		0x0a100000
/* The card's device tree, as the firmware names it on p1: the board's
 * fragment (openipc/<board>_config) sets it */
#define OPENIPC_FDTFILE			CONFIG_DEFAULT_FDT_FILE

/* The vendor kernel's console: its FIQ debugger on UART2, at the boot
 * ROM's and U-Boot's 1.5 Mbaud */
#define OPENIPC_CONSOLE			"ttyFIQ0,1500000"

/*
 * MMC: the eMMC is mmc 0, the card mmc 1, in U-Boot (the aliases of
 * rk3588-u-boot.dtsi / rk356x-u-boot.dtsi) as in the kernel. The card is
 * the firmware's SD image: FAT p1 with Image and the device tree, ext4 p2
 * the root, and the Rockchip loader in the gap before p1. The eMMC has
 * OpenIPC's layout from 0 with no partition table: boot (32 KiB spare,
 * the loader at 32 KiB, u-boot.itb at 8 MiB), env (CONFIG_ENV_OFFSET,
 * 0xfc0000; on the card at the same offset), kernel (a uImage or FIT,
 * bootm) and the ext4 root, given to the kernel as blkdevparts=.
 */
#define OPENIPC_EMMC_DEV		0
#define OPENIPC_SD_DEV			1
#define OPENIPC_MMC_PARTS		"16128k(boot),256k(env),32768k(kernel),-(rootfs)"
/* The kernel partition, in 512-byte blocks, and in bytes */
#define OPENIPC_MMC_KERNEL_BLK		0x8000
#define OPENIPC_MMC_KERNEL_BLKS		0x10000
#define OPENIPC_MMC_KERNEL_SIZE		0x2000000
/* The root partition: its number in that list, its first block */
#define OPENIPC_MMC_ROOT_PART		4
#define OPENIPC_MMC_ROOT_BLK		0x18000

/* Ramoops and the boot counter atop the first bank (mach-rockchip/openipc.c) */
#define OPENIPC_RK_KEEP_SIZE		0x9000

#define OPENIPC_VENDOR			"rockchip"
#ifdef __has_include
#if !__has_include("openipc-common.h")
#error "openipc-common.h is the shared OpenIPC layer: build with build.sh, which lays it over the tree"
#endif
#endif
#include "openipc-common.h"

#endif

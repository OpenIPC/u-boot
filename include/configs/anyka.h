/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Anyka AK39: memory map, console and timer, and the parameters of the
 * shared OpenIPC layer, openipc-common.h, which build.sh lays over the tree.
 */

#ifndef __ANYKA_H
#define __ANYKA_H

#include <asm/arch/anyka.h>

#define CONFIG_SYS_SDRAM_BASE		AK_DDR_BASE
/* The DDR2 in the package: the AK3919s and the AK3918AV100X carry 128 MiB */
#if defined(CONFIG_TARGET_AK3919EV300) || defined(CONFIG_TARGET_AK3919EV330) || \
	defined(CONFIG_TARGET_AK3918EV331) || defined(CONFIG_TARGET_AK3918AV100X)
#define PHYS_SDRAM_1_SIZE		0x08000000
#else
#define PHYS_SDRAM_1_SIZE		0x04000000
#endif

/* The boot ROM (EV330: its first stage) copies U-Boot to its link address */
#define CONFIG_SYS_UBOOT_BASE		CONFIG_SYS_TEXT_BASE

/* board_init_f() stack and global data, below U-Boot */
#define CONFIG_SYS_INIT_RAM_ADDR	(AK_DDR_BASE + 0x700000)
#define CONFIG_SYS_INIT_RAM_SIZE	0x100000

/* Timer 1 at the crystal rate, read by timer_read_counter() */
#define CONFIG_SYS_TIMER_RATE		AK_XTAL_HZ

#define OPENIPC_VENDOR			"anyka"
/* Linux's share of the DDR (mem=); the rest is the media pool */
#if defined(CONFIG_AK39_EV200)
#define OPENIPC_OSMEM			"40M"
#elif PHYS_SDRAM_1_SIZE == 0x08000000
#define OPENIPC_OSMEM			"128M"
#else
#define OPENIPC_OSMEM			"64M"
#endif
#define OPENIPC_BASEADDR		0x82000000
#define OPENIPC_CONSOLE			"ttySAK0,115200"
/* The flash's MTD name in the vendor kernels */
#define OPENIPC_SFC			"spi0.0"

#ifdef __has_include
#if !__has_include("openipc-common.h")
#error "openipc-common.h is the shared OpenIPC layer: build with build.sh, which lays it over the tree"
#endif
#endif
#include "openipc-common.h"

#endif

/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Recorders on Molchip's FY01 (MC6630, MC6830): memory map, and the
 * parameters of the OpenIPC layer, which is not on this branch (see
 * fullhan.h).
 *
 * Boot chain: mask ROM -> first stage (flash 0, board/fullhan/fy01boot:
 * clocks, DDR) -> U-Boot (0x8000 on NOR, 0x20000 on NAND) -> Linux.
 */

#ifndef __FY01_H
#define __FY01_H

#include <asm/arch/fy01.h>
#include <linux/sizes.h>

#define CONFIG_SYS_SDRAM_BASE		FY_DDR_BASE

/* board_init_f()'s stack and global data, below U-Boot */
#define CONFIG_SYS_INIT_RAM_ADDR	(FY_DDR_BASE + 0x1400000)
#define CONFIG_SYS_INIT_RAM_SIZE	0x100000

/* Keep the initrd and the tags where the kernel maps them */
#define CONFIG_SYS_BOOTMAPSZ		SZ_64M

#define OPENIPC_VENDOR		"fullhan"

/* The rest of the DDR is the media zone's: load_fullhan places it there */
#define OPENIPC_OSMEM		"128M"

/* Clear of the kernel as it unpacks */
#define OPENIPC_BASEADDR	0x82000000

/* The flash's MTD name in the 4.9 kernel */
#define OPENIPC_SFC_NOR		"spi-nor"
#define OPENIPC_SFC_NAND	"spi-nand"

/* For the NAND build */
#define CONFIG_SYS_MAX_NAND_DEVICE	1

#ifdef __has_include
#if !__has_include("openipc-common.h")
#error "openipc-common.h is missing: build with build.sh, which brings the shared OpenIPC layer"
#endif
#endif
#include "openipc-common.h"

#endif

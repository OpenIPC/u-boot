/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Fullhan camera SoCs: memory map, console and timer, and the parameters
 * of the OpenIPC layer. The layer itself is not on this branch:
 * common/openipc.c, include/openipc.h, include/configs/openipc-common.h and
 * openipc/common.config are the one copy every SoC family shares, in
 * shared/ on the openipc branch, and build.sh lays them over this tree.
 * The default environment, the bootargs and the boot command are there;
 * here is only what differs on Fullhan. openipc-common.h lists the
 * parameters and their defaults.
 */

#ifndef __FULLHAN_H
#define __FULLHAN_H

#include <asm/arch/fullhan.h>

#define CONFIG_SYS_SDRAM_BASE		FH_DDR_BASE

/* The boot ROM (or its first stage) loads U-Boot at its link address */
#define CONFIG_SYS_UBOOT_BASE		CONFIG_SYS_TEXT_BASE

/* board_init_f() stack and global data, below U-Boot */
#define CONFIG_SYS_INIT_RAM_ADDR	(FH_DDR_BASE + 0x700000)
#define CONFIG_SYS_INIT_RAM_SIZE	0x100000

/* DesignWare 16550 with 32-bit registers */
#define CONFIG_SYS_NS16550_SERIAL
#define CONFIG_SYS_NS16550_REG_SIZE	(-4)
#define CONFIG_SYS_NS16550_CLK		FH_UART_CLK
#define CONFIG_SYS_NS16550_COM1		FH_UART0_BASE

#define CONFIG_SYS_TIMER_RATE		FH_TIMER_RATE
#define CONFIG_SYS_TIMER_COUNTER	FH_TIMER0_VALUE
#define CONFIG_SYS_TIMER_COUNTS_DOWN

#define OPENIPC_VENDOR		"fullhan"

/*
 * Kernel memory (mem=). The media pool (vmm.ko's mmz) and the ARC's
 * firmware go above it: OpenIPC's load_fullhan places the pool at
 * 0xA2000000 on V200 and at 0xA1D00000 on V100, and the SDKs recommend the
 * same for the others. FH8626V100's kernel reserves its media and ARC
 * memory from its device tree, so it is given all of the DDR.
 */
#if defined(CONFIG_FULLHAN_V200) || defined(CONFIG_FULLHAN_865X) || \
	defined(CONFIG_FULLHAN_V201)
#define OPENIPC_OSMEM		"32M"
#elif defined(CONFIG_FULLHAN_8626)
#define OPENIPC_OSMEM		"64M"
#else
#define OPENIPC_OSMEM		"29M"
#endif

/* Where the vendor U-Boots load the kernel, clear of it as it unpacks */
#define OPENIPC_BASEADDR	0xA1000000

/*
 * The flash's MTD name in the kernels OpenIPC boots: the SPI device under
 * 4.9's spi-nor, the m25p80 platform data's name under 3.0.8. FH8626V100
 * runs 4.9 (OpenIPC/linux fullhan-fh8852v200), whatever the vendor's
 * 3.0.8 SDK for it used.
 */
#if defined(CONFIG_FULLHAN_V200) || defined(CONFIG_FULLHAN_865X) || \
	defined(CONFIG_FULLHAN_V201) || defined(CONFIG_FULLHAN_8626)
#define OPENIPC_SFC		"spi0.0"
#else
#define OPENIPC_SFC		"spi_flash"
#endif

/*
 * FH8626V100 U-Boots before this one defaulted mtdids to the 3.0.8
 * kernels' "spi_flash": with that name saved, the 4.9 kernel ignores
 * mtdparts and cannot mount its root
 */
#ifdef CONFIG_FULLHAN_8626
#define OPENIPC_STALE_MTDIDS	"spi_flash"
#endif

/* A plain make has no shared layer: say how to get it. GCC before 5 has
 * no __has_include and goes straight to the include. */
#ifdef __has_include
#if !__has_include("openipc-common.h")
#error "openipc-common.h is missing: build with build.sh, which brings the shared OpenIPC layer"
#endif
#endif
#include "openipc-common.h"

#endif

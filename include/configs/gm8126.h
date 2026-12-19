/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Grain Media GM8126: memory map, console and timer, and the parameters of
 * the shared OpenIPC layer, openipc-common.h, which build.sh lays over the
 * tree.
 */

#ifndef __GM8126_H
#define __GM8126_H

#include <asm/arch/gm8126.h>

#define CONFIG_SYS_SDRAM_BASE		GM_DDR_BASE

/* nsboot loads U-Boot to DDR 0, its link address */
#define CONFIG_SYS_UBOOT_BASE		CONFIG_SYS_TEXT_BASE

/* board_init_f() stack and global data, above U-Boot */
#define CONFIG_SYS_INIT_RAM_ADDR	(GM_DDR_BASE + 0x700000)
#define CONFIG_SYS_INIT_RAM_SIZE	0x100000

/* FTUART010: a 16550 with 32-bit registers, at 30 MHz / 16: nsboot */
#define CONFIG_SYS_NS16550_SERIAL
#define CONFIG_SYS_NS16550_REG_SIZE	(-4)
#define CONFIG_SYS_NS16550_CLK		GM_UART_CLK
#define CONFIG_SYS_NS16550_COM1		GM_UART0_BASE

/* Timer 0 counting APB clocks down */
#define CONFIG_SYS_TIMER_RATE		gm_apb_hz()
#define CONFIG_SYS_TIMER_COUNTER	GM_TIMER0_COUNTER
#define CONFIG_SYS_TIMER_COUNTS_DOWN

#define OPENIPC_VENDOR			"grainmedia"
#define OPENIPC_BASEADDR		0x01000000
/*
 * osmem is set from the DDR size at boot. No gmmem: the GM8126's kernels
 * do not read it (the vendor 2.6.28 sizes its frammap pool itself,
 * OpenIPC's takes video buffers from CMA), so it would only go out empty
 */
#define OPENIPC_MEMARGS_HEAD		"mem=\\${osmem} "
/* The flash's MTD name in the vendor kernels */
#define OPENIPC_SFC			"nor-flash"
#ifdef __has_include
#if !__has_include("openipc-common.h")
#error "openipc-common.h is the shared OpenIPC layer: build with build.sh, which lays it over the tree"
#endif
#endif
#include "openipc-common.h"

#endif

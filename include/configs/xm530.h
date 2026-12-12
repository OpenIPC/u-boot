/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Xiongmai XM510 and later: memory map, console and timer, and the parameters
 * of the shared OpenIPC layer, openipc-common.h, which build.sh lays over the
 * tree.
 */

#ifndef __XM530_H
#define __XM530_H

#include <asm/arch/xm.h>

#define CONFIG_SYS_SDRAM_BASE		XM_DDR_BASE
#define PHYS_SDRAM_1_SIZE		XM_DDR_MAX

/*
 * board_init_f() stack, global data and early malloc: in DDR, which
 * lowlevel_init has brought up
 */
#define CONFIG_SYS_INIT_RAM_ADDR	(XM_DDR_BASE + 0x100000)
#define CONFIG_SYS_INIT_RAM_SIZE	0x10000

#define CONFIG_PL011_CLOCK		XM_XCLK
#define CONFIG_PL01x_PORTS		{ (void *)XM_UART0_BASE }

#define CONFIG_SYS_TIMER_RATE		(XM_XCLK / XM_TIMER_PRESCALE)
#define CONFIG_SYS_TIMER_COUNTER	XM_TIMER_VALUE
#define CONFIG_SYS_TIMER_COUNTS_DOWN

#include <linux/stringify.h>

#define OPENIPC_VENDOR			"xiongmai"
/* Linux's share of the DDR (mem=); the vendor's media memory follows */
#if defined(CONFIG_TARGET_XM510)
#define OPENIPC_OSMEM		"18M"
#elif defined(CONFIG_TARGET_XM550)
#define OPENIPC_OSMEM		"80M"
#elif defined(CONFIG_TARGET_XM530V200)
/* of 128 MiB, as the vendor's own environment: 2 x SC2336 spliced to
 * 2304x2592 with a snapshot fit to 56M, the snapshot fails at 60M */
#define OPENIPC_OSMEM		"48M"
#elif defined(CONFIG_TARGET_XM533)
/* of 64 MiB: a 5 MP SC500AI (2880x1624) with a snapshot fits to 20M, its
 * snapshot fails at 22M */
#define OPENIPC_OSMEM		"20M"
#elif defined(CONFIG_XM535D1)
/* of 64 MiB: 2 x SC2336 spliced to 1920x2160 with a snapshot fits to 22M,
 * its snapshot fails at 24M */
#define OPENIPC_OSMEM		"22M"
#elif defined(CONFIG_XM535D2)
/* of 128 MiB: three cameras' six streams with a snapshot fit to 68M,
 * the snapshot fails at 72M */
#define OPENIPC_OSMEM		"68M"
#elif defined(CONFIG_XM535W1)
/* of 64 MiB: a 5 MP SC500AI with a snapshot fits to 28M, its snapshot
 * fails at 32M */
#define OPENIPC_OSMEM		"28M"
#elif defined(CONFIG_TARGET_XM232)
/* of 64 MiB: 2 x SC2336 spliced to 1920x2160 with a snapshot fits at 32M;
 * at the vendor's 33M the snapshot fails */
#define OPENIPC_OSMEM		"32M"
#elif defined(CONFIG_XM8536D)
/* of 256 MiB: the vendor's own (NBD88X09S-KL), not measured: the NVR has no
 * encoder, so the stream and snapshot measurement does not apply */
#define OPENIPC_OSMEM		"136M"
#elif defined(CONFIG_TARGET_XM8520D)
/* of 128 MiB (LM boards) or 256 MiB (MH): the vendor's own on the LM */
#define OPENIPC_OSMEM		"68M"
#elif defined(CONFIG_XM8536E)
/* of 256 MiB: the vendor's own (NBD88X16S-KL-V3), not measured, as above */
#define OPENIPC_OSMEM		"145M"
#elif defined(CONFIG_TARGET_XM8521DV200)
/* of 256 MiB: the vendor's own */
#define OPENIPC_OSMEM		"100M"
#else
#define OPENIPC_OSMEM		"32M"
#endif
#define OPENIPC_BASEADDR		0x81000000
#define OPENIPC_CONSOLE			"ttyAMA0,115200"
/* The flash's MTD name in the vendor kernels */
#define OPENIPC_SFC			"xm_sfc"

#ifdef __has_include
#if !__has_include("openipc-common.h")
#error "openipc-common.h is the shared OpenIPC layer: build with build.sh, which lays it over the tree"
#endif
#endif
#include "openipc-common.h"

#endif

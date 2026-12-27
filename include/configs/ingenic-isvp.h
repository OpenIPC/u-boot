/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Ingenic T-series ISVP cameras: memory map, and the parameters of the
 * OpenIPC layer. The hardware set-up is in mach/ingenic.h. The layer itself
 * is not on this branch: common/openipc.c, include/openipc.h,
 * include/configs/openipc-common.h and openipc/common.config are the one
 * copy every SoC family shares, in shared/ on the openipc branch, and
 * build.sh lays them over this tree. The default environment, the bootargs
 * and the boot command are there; here is only what differs on Ingenic.
 * openipc-common.h lists the parameters and their defaults.
 */

#ifndef __INGENIC_ISVP_H
#define __INGENIC_ISVP_H

/* cached (KSEG0) address; the board_init_f() stack is 4 MiB above it */
#define CONFIG_SYS_SDRAM_BASE		0x80000000
#define CONFIG_SYS_INIT_SP_OFFSET	0x400000

/* The DDR in the package */
#if defined(CONFIG_T40A)
#define PHYS_SDRAM_1_SIZE		0x40000000
#elif defined(CONFIG_T40XP) || defined(CONFIG_T41ZX) || defined(CONFIG_T41XQ)
#define PHYS_SDRAM_1_SIZE		0x10000000
#elif defined(CONFIG_A1)
/* read from the chip: gd->ram_size */
#elif defined(CONFIG_DDR2_128M) || defined(CONFIG_DDR3_128M) || \
    defined(CONFIG_T23X) || defined(CONFIG_T40N) || defined(CONFIG_T41N) || \
    defined(CONFIG_T41NQ) || defined(CONFIG_T41A)
#define PHYS_SDRAM_1_SIZE		0x08000000
#else
#define PHYS_SDRAM_1_SIZE		0x04000000
#endif

#define CONFIG_SYS_MONITOR_LEN		(512 * 1024)

#ifdef CONFIG_JZ_SFC_NAND
#define CONFIG_SYS_MAX_NAND_DEVICE	1
#endif

#define OPENIPC_VENDOR		"ingenic"

/*
 * Kernel memory (mem=) from the start of the DDR, and above it the media
 * drivers' reserved memory (rmem=), as u-boot-ingenic set them up; on the
 * T40 also the NPU's (nmem), as u-boot-t40 set them up, which left the
 * T40A at the 64 MiB defaults; on the T41 as the T41 SDK's bootargs have
 * them, but for the T41A: the SDK gives it the 256 MiB parts' split, which
 * reaches past its 128 MiB (W631GU6NG, as the T41N), so it has the T41N's.
 */
#if defined(CONFIG_A1)
/* the 256 MiB parts, a1_memory_env() sets the others'; the media drivers
 * take their memory from Linux, rmem is the boot counter's and ramoops' */
#define OPENIPC_OSMEM		"255M"
#define OPENIPC_RMEM		"1M@0xff00000"
#define A1L_OSMEM		"127M"
#define A1L_RMEM		"1M@0x7f00000"
#elif defined(CONFIG_T41L) || defined(CONFIG_T41LQ)
#define OPENIPC_OSMEM		"32M"
#define OPENIPC_RMEM		"32M@0x2000000"
#elif defined(CONFIG_T41N) || defined(CONFIG_T41NQ) || defined(CONFIG_T41A)
#define OPENIPC_OSMEM		"48M"
#define OPENIPC_RMEM		"64M@0x3000000"
#define OPENIPC_NMEM		"16M@0x7000000"
#elif defined(CONFIG_T41ZX) || defined(CONFIG_T41XQ)
#define OPENIPC_OSMEM		"100M"
#define OPENIPC_RMEM		"128M@0x6400000"
#define OPENIPC_NMEM		"28M@0xE400000"
#elif defined(CONFIG_T40N)
#define OPENIPC_OSMEM		"48M"
#define OPENIPC_RMEM		"64M@0x3000000"
#define OPENIPC_NMEM		"16M@0x7000000"
#elif defined(CONFIG_T40XP)
#define OPENIPC_OSMEM		"100M"
#define OPENIPC_RMEM		"128M@0x6400000"
#define OPENIPC_NMEM		"28M@0xE400000"
#elif PHYS_SDRAM_1_SIZE == 0x08000000
#define OPENIPC_OSMEM		"64M"
#define OPENIPC_RMEM		"64M@0x4000000"
#else
#define OPENIPC_OSMEM		"40M"
#define OPENIPC_RMEM		"24M@0x2800000"
#endif

/* The kernel's memory arguments: mem= and rmem= (nmem stays in the
 * environment only, not in the bootargs, as u-boot-t40 had it) */
#define OPENIPC_MEMARGS_HEAD	"mem=\\${osmem} rmem=\\${rmem} "

#ifdef OPENIPC_NMEM
#define OPENIPC_ENV_NMEM	"nmem=" OPENIPC_NMEM "\0"
#else
#define OPENIPC_ENV_NMEM	""
#endif
/* The NAND image loads a FIT or uImage of up to 32 MiB from the UBIFS */
#ifdef CONFIG_JZ_SFC_NAND
#define OPENIPC_ENV_BOOTM_SIZE	"bootm_size=0x2000000\0"
#else
#define OPENIPC_ENV_BOOTM_SIZE	""
#endif
#define OPENIPC_ENV_EXTRA \
	"rmem=" OPENIPC_RMEM "\0" OPENIPC_ENV_NMEM OPENIPC_ENV_BOOTM_SIZE

/* Where the kernel is loaded */
#ifdef CONFIG_A1
#define OPENIPC_BASEADDR	0x82000000
#else
#define OPENIPC_BASEADDR	0x80600000
#endif

#define OPENIPC_CONSOLE		"ttyS1,115200"

/*
 * The flash's MTD name in the vendor kernels: drivers/mtd/devices/jz_sfc,
 * the T41's jz_sfc_v1 with the flash on SFC0, and the ingenic_sfc_v1/v2
 * NAND drivers. The environment's medium picks the one used.
 */
#ifdef CONFIG_T41
#define OPENIPC_SFC_NOR		"sfc0_nor"
#else
#define OPENIPC_SFC_NOR		"jz_sfc"
#endif
#define OPENIPC_SFC_NAND	"sfc_nand"

/*
 * OpenIPC firmware is published per family (soc=t31, uImage.t31), the
 * bootloader per target (u-boot-t31n-nor.bin)
 */
#define OPENIPC_UBFILE \
	"u-boot-" CONFIG_PRODUCT_SOCMODEL "-" OPENIPC_MEDIUM_NAME ".bin"

/* A plain make has no shared layer: say how to get it. GCC before 5 has
 * no __has_include and goes straight to the include. */
#ifdef __has_include
#if !__has_include("openipc-common.h")
#error "openipc-common.h is missing: build with build.sh, which brings the shared OpenIPC layer"
#endif
#endif
#include "openipc-common.h"

#ifdef CONFIG_A1
/* The kernel is larger than the 2 MiB others read */
#undef OPENIPC_MTDS_LITE
#define OPENIPC_MTDS_LITE \
	"kernaddr=" __stringify(OPENIPC_KERNADDR) "\0kernsize=0x400000\0" \
	"rootaddr=0x450000\0rootsize=0x3b0000\0"
#undef OPENIPC_MTDS_SET
#define OPENIPC_MTDS_SET(rootaddr, kernsize, rootsize) \
	"setenv kernaddr " __stringify(OPENIPC_KERNADDR) "; setenv kernsize 0x400000; setenv rootaddr 0x450000; setenv rootsize 0x3b0000"
#endif

#endif

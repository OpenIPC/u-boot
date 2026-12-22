/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * The HiSilicon/Goke family's side of the OpenIPC layer: its settings and
 * the parameters of the shared default environment
 * (include/configs/openipc-common.h, laid over this branch from shared/ on
 * the openipc branch). A SoC's config header may define OPENIPC_* before
 * including this file, last.
 */

#ifndef __OPENIPC_HISILICON_H
#define __OPENIPC_HISILICON_H

/* Console */
#undef CONFIG_SYS_PROMPT
#define CONFIG_SYS_PROMPT "OpenIPC # "

#ifndef CONFIG_SYS_NAND_MAX_CHIPS
#define CONFIG_SYS_NAND_MAX_CHIPS 1
#endif

/* Legacy `gpio status` prints banks and the live pad-mux function */
#ifdef CONFIG_HI_GPIO
#ifndef __ASSEMBLY__
void hi_gpio_status(void);
#endif
#define gpio_status() hi_gpio_status()
#endif

/* All targets boot legacy kernels via ATAGs (no DTB in the boot flow) */
#define CONFIG_SUPPORT_PASSING_ATAGS 1
#define CONFIG_SETUP_MEMORY_TAGS 1
#define CONFIG_CMDLINE_TAG 1
#define CONFIG_INITRD_TAG 1

/* Vendor naming */
#ifdef VENDOR_HISILICON
#define VENDOR "hisilicon"
#else
#define VENDOR "goke"
#endif

/*
 * The NOR layout: the boot partition, the environment after it at
 * OPENIPC_ENV_OFFSET, and the firmware after that at OPENIPC_KERNADDR, with
 * the rootfs slots of the fixed lite (2 MiB kernel) and ultimate (3 MiB
 * kernel) layouts. A 256 KiB boot partition unless the SoC's header gives
 * its own -- all of them, as literals: they are spelled into the default
 * environment. The vendor headers' CONFIG_ENV_* are overridden.
 */
#ifndef OPENIPC_ENV_OFFSET
#define OPENIPC_ENV_OFFSET 0x40000
#define OPENIPC_ENV_SIZE 0x10000
#endif
#undef CONFIG_ENV_OFFSET
#undef CONFIG_ENV_SIZE
#undef CONFIG_ENV_SECT_SIZE
#define CONFIG_ENV_OFFSET OPENIPC_ENV_OFFSET
#define CONFIG_ENV_SIZE OPENIPC_ENV_SIZE
#define CONFIG_ENV_SECT_SIZE 0x10000

#ifndef OPENIPC_KERNADDR
#define OPENIPC_KERNADDR 0x50000
#define OPENIPC_ROOTADDR_LITE 0x250000
#define OPENIPC_ROOTADDR_ULTIMATE 0x350000
#endif
#define CONFIG_ENV_KERNADDR OPENIPC_KERNADDR
#define CONFIG_ENV_KERNSIZE 0x200000
#define CONFIG_ENV_ROOTADDR OPENIPC_ROOTADDR_LITE
#define CONFIG_ENV_ROOTSIZE 0x500000

/* gzip image header */
#define GZIP_HEAD_SIZE   0x10
#define HEAD_MAGIC_NUM0 0x70697a67 /* 'g''z''i''p' */
#define HEAD_MAGIC_NUM0_OFFSET 0x8
#define HEAD_MAGIC_NUM1 0x64616568 /* 'h''e''a''d' */
#define HEAD_MAGIC_NUM1_OFFSET 0xc
#define COMPRESSED_SIZE_OFFSET      0x0
#define UNCOMPRESSED_SIZE_OFFSET    0x4

/* Per-family defaults */
#if defined(CONFIG_TARGET_HI3516CV200_FAMILY) || \
	defined(CONFIG_TARGET_HI3516CV300_FAMILY) || \
	defined(CONFIG_TARGET_HI3518EV100_FAMILY) || \
	defined(CONFIG_TARGET_HI3516AV100_FAMILY) || \
	defined(CONFIG_TARGET_HI3536DV100_FAMILY) || \
	defined(CONFIG_TARGET_HI3536CV100_FAMILY) || \
	defined(CONFIG_TARGET_HI3521DV100_FAMILY) || \
	defined(CONFIG_TARGET_HI3521A_FAMILY) || \
	defined(CONFIG_TARGET_HI3520DV100_FAMILY) || \
	defined(CONFIG_TARGET_HI3535) || \
	defined(CONFIG_TARGET_HI3519V101_FAMILY)
#define OPENIPC_BASEADDR 0x82000000
#define OPENIPC_OSMEM "32M"
#elif defined(CONFIG_HI35XX_FAMILY_V500)
#define OPENIPC_BASEADDR 0x82000000
#define OPENIPC_OSMEM "128M"
#elif defined(CONFIG_ARCH_BSP)
#ifndef OPENIPC_OSMEM
#define OPENIPC_OSMEM "32M"
#endif
#else /* XMedia / Goke */
#undef CONFIG_SYS_LOAD_ADDR
#define CONFIG_SYS_LOAD_ADDR 0x42000000
#ifndef OPENIPC_OSMEM
#define OPENIPC_OSMEM "32M"
#endif
#endif

#ifndef OPENIPC_BASEADDR
#define OPENIPC_BASEADDR CONFIG_SYS_LOAD_ADDR
#endif

#undef CONFIG_SYS_BOOTCOUNT_ADDR
#define CONFIG_SYS_BOOTCOUNT_ADDR (CONFIG_SYS_SDRAM_BASE + 0x1f20000)

#if defined(VENDOR_HISILICON) && !defined(OPENIPC_BOOTLIMIT)
#define OPENIPC_BOOTLIMIT 0
#endif


/* ---------- The shared environment's parameters ---------- */

#define OPENIPC_VENDOR VENDOR
#define OPENIPC_CONSOLE "ttyAMA0,115200"

/* The flash's MTD name in the kernels */
#if defined(VENDOR_HISILICON) && !defined(CONFIG_ARCH_BSP)
#define OPENIPC_SFC_NOR "hi_sfc"
#define OPENIPC_SFC_NAND "hinand"
#else
#define OPENIPC_SFC_NOR "sfc"
#define OPENIPC_SFC_NAND "nand"
#endif

#if defined(CONFIG_FMC_SPI_NAND) || defined(CONFIG_NAND_HISNFC100)
#define OPENIPC_SPI_NAND

/* Environment lives in the NAND 'env' partition. env/nand.c erases, writes
 * and reads only within CONFIG_ENV_RANGE, which Kconfig derives from its
 * own 64 KiB ENV_SIZE: it has to follow the size given here, or saveenv
 * stops after one block and fails, and every boot falls back to the default
 * environment. */
#undef CONFIG_ENV_OFFSET
#undef CONFIG_ENV_SIZE
#undef CONFIG_ENV_SECT_SIZE
#undef CONFIG_ENV_RANGE
#define CONFIG_ENV_OFFSET 0xc0000
#define CONFIG_ENV_SIZE 0x40000
#define CONFIG_ENV_SECT_SIZE 0x20000
#define CONFIG_ENV_RANGE CONFIG_ENV_SIZE

/* bootm_size keeps the relocated FDT inside the kernel's lowmem
 * (mem=${osmem}): bootm otherwise puts it at the top of RAM, which the
 * kernel no longer maps once paging_init() honours mem=, and it dies
 * silently in unflatten_device_tree(). */
#define OPENIPC_ENV_EXTRA "bootm_size=0x2000000\0"

#define CONFIG_SYS_MALLOC_LEN (32 * SZ_128K)
#else
#define OPENIPC_SPI_NOR
#endif

/* A plain make has no shared layer: say how to get it. GCC before 5 has
 * no __has_include and goes straight to the include. */
#ifdef __has_include
#if !__has_include("openipc-common.h")
#error "openipc-common.h is missing: build with build.sh, which brings the shared OpenIPC layer"
#endif
#endif
#include "openipc-common.h"

/* Common non-environment settings */
#if defined(CONFIG_ARCH_BSP)
#define CONFIG_SYS_INIT_RAM_ADDR 0x41700000
#define CONFIG_SYS_INIT_RAM_SIZE 0x4000
#elif !defined(CONFIG_HI35XX_FAMILY_V500) && \
	!defined(CONFIG_TARGET_HI3516CV200_FAMILY) && \
	!defined(CONFIG_TARGET_HI3516CV300_FAMILY) && \
	!defined(CONFIG_TARGET_HI3518EV100_FAMILY) && \
	!defined(CONFIG_TARGET_HI3516AV100_FAMILY) && \
	!defined(CONFIG_TARGET_HI3536DV100_FAMILY) && \
	!defined(CONFIG_TARGET_HI3536CV100_FAMILY) && \
	!defined(CONFIG_TARGET_HI3521DV100_FAMILY) && \
	!defined(CONFIG_TARGET_HI3521A_FAMILY) && \
	!defined(CONFIG_TARGET_HI3520DV100_FAMILY) && \
	!defined(CONFIG_TARGET_HI3535) && \
	!defined(CONFIG_TARGET_HI3519V101_FAMILY)
#define CONFIG_SYS_INIT_RAM_ADDR 0x04000000
#define CONFIG_SYS_INIT_RAM_SIZE 0x14000
#endif

#ifdef CONFIG_HI35XX_FAMILY_V500
#undef CONFIG_OSD_ENABLE

#define CONFIG_SYS_MEMTEST_START       CONFIG_SYS_SDRAM_BASE + 0x400
#define CONFIG_SYS_MEMTEST_END         PHYS_SDRAM_1_SIZE - 0x1000000

#if (CONFIG_AUTO_UPDATE == 1)
#define CONFIG_AUTO_UPDATE_ADAPTATION   1
#define CONFIG_AUTO_SD_UPDATE     1

#ifndef CONFIG_MINI_BOOT
#define CONFIG_CMD_FAT          1
#endif
#endif

#define CONFIG_SD_BOOT 1
#define CONFIG_SPI_BOOT 1
#endif

#if defined(CONFIG_HI35XX_FAMILY_V500) || \
	defined(CONFIG_TARGET_HI3516CV200_FAMILY) || \
	defined(CONFIG_TARGET_HI3516CV300_FAMILY) || \
	defined(CONFIG_TARGET_HI3518EV100_FAMILY) || \
	defined(CONFIG_TARGET_HI3516AV100_FAMILY) || \
	defined(CONFIG_TARGET_HI3536DV100_FAMILY) || \
	defined(CONFIG_TARGET_HI3536CV100_FAMILY) || \
	defined(CONFIG_TARGET_HI3521DV100_FAMILY) || \
	defined(CONFIG_TARGET_HI3521A_FAMILY) || \
	defined(CONFIG_TARGET_HI3520DV100_FAMILY) || \
	defined(CONFIG_TARGET_HI3535) || \
	defined(CONFIG_TARGET_HI3519V101_FAMILY)
#define CONFIG_BOOTDELAY 1
#endif

#endif /* __OPENIPC_HISILICON_H */

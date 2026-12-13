/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Allwinner camera SoCs with the OpenIPC environment: V3s, V831/V833,
 * V851s
 */
#ifndef __CONFIG_H
#define __CONFIG_H

#include <configs/sunxi-common.h>

#ifdef CONFIG_MACH_SUN8I_V831
/*
 * The nonsec switch finds the GIC through CBAR otherwise; name it, as
 * on the arndale: QEMU's Cortex-A7 reads CBAR as 0
 */
#define CONFIG_ARM_GIC_BASE_ADDRESS	SUNXI_GIC400_BASE

/* DRAM in the package: 64 MiB of DDR2 (V831) or 128 MiB of DDR3 (V833) */
#if CONFIG_DRAM_SUN8I_V831_TYPE == 3
#define PHYS_SDRAM_1_SIZE		0x08000000
#else
#define PHYS_SDRAM_1_SIZE		0x04000000
#endif
#endif

#ifdef CONFIG_MACH_SUN8I_V851S
#define CONFIG_ARM_GIC_BASE_ADDRESS SUNXI_GIC400_BASE
#endif

#if defined(CONFIG_MACH_SUN8I_V3S) || defined(CONFIG_MACH_SUN8I_V851S)
/* 64 MiB of DDR2 in the package */
#define PHYS_SDRAM_1_SIZE		0x04000000
#endif

/* The OpenIPC environment instead of sunxi-common's distro one */
#ifdef CONFIG_OPENIPC
#undef CONFIG_EXTRA_ENV_SETTINGS
#undef CONFIG_BOOTCOMMAND
#define OPENIPC_VENDOR			"allwinner"
/* Linux's share of the DDR (mem=) */
#if PHYS_SDRAM_1_SIZE == 0x08000000
#define OPENIPC_OSMEM			"128M"
#else
#define OPENIPC_OSMEM			"64M"
#endif
#define OPENIPC_BASEADDR		0x41000000
/* V831 and V833 share PRODUCT_SOC "v83x": the U-Boot image is the model's */
#define OPENIPC_UBFILE			"u-boot-" CONFIG_PRODUCT_SOCMODEL "-nor.bin"
/* The flash's MTD name in the kernels */
#define OPENIPC_SFC			"spi0.0"
#ifdef __has_include
#if !__has_include("openipc-common.h")
#error "openipc-common.h is the shared OpenIPC layer: build with build.sh, which lays it over the tree"
#endif
#endif
#include "openipc-common.h"
#endif

#endif /* __CONFIG_H */

/* SPDX-License-Identifier: GPL-2.0+ */
#ifndef __RV11XX_KEEP_H
#define __RV11XX_KEEP_H

#include <linux/sizes.h>

/* Ramoops and the boot counter, above U-Boot at the top of the DRAM */
#define RV11XX_RAMOOPS_SIZE	0x8000
#define RV11XX_KEEP_SIZE	(RV11XX_RAMOOPS_SIZE + SZ_4K)

int rv11xx_keep_fdt(void *blob);

#endif

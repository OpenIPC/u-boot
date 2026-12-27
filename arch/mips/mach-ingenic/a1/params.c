// SPDX-License-Identifier: GPL-2.0+
/*
 * Ingenic A1: the clocks and DDR values of the package the eFuse names
 *
 * Copyright (C) 2023 Ingenic Semiconductor Co.,Ltd
 */

#include <common.h>
#include <asm/io.h>
#include <a1_ddr.h>

#define A1_EFUSE_CHIP_TYPE	0xb3540250

/* In .data: read before the SPL clears its BSS and before U-Boot relocates */
const struct a1_ddr_params *pddr_params __section(".data");

static const struct {
	unsigned short chip;
	struct a1_ddr_params p;
} a1_params[] = {
	{ A1_CHIP_A1N, {
#include "a1n_ddr.h"
	} },
	{ A1_CHIP_A1X, {
#include "a1x_ddr.h"
	} },
	{ A1_CHIP_A1L, {
#include "a1l_ddr.h"
	} },
	{ A1_CHIP_A1A, {
#include "a1a_ddr.h"
	} },
	{ A1_CHIP_A1NT, {
#include "a1nt_ddr.h"
	} },
};

unsigned short a1_chip_type(void)
{
	return readl((void __iomem *)A1_EFUSE_CHIP_TYPE) >> 16;
}

bool a1_params_init(void)
{
	unsigned short chip = a1_chip_type();
	int i;

	for (i = 0; i < ARRAY_SIZE(a1_params); i++) {
		if (a1_params[i].chip == chip) {
			pddr_params = &a1_params[i].p;
			return true;
		}
	}
	return false;
}

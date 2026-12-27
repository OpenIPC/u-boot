/* SPDX-License-Identifier: GPL-2.0+ */
/* Ingenic A1: the clocks and DDR register values of one package */

#ifndef __A1_DDR_H
#define __A1_DDR_H

#include <linux/types.h>

struct a1_ddr_params {
	const char *name;
	u32 DDRC_CFG_VALUE;
	u32 DDRC_CTRL_VALUE;
	u32 DDRC_DLMR_VALUE;
	u32 DDRC_MMAP0_VALUE;
	u32 DDRC_MMAP1_VALUE;
	u32 DDRC_REFCNT_VALUE;
	u32 DDRC_TIMING1_VALUE;
	u32 DDRC_TIMING2_VALUE;
	u32 DDRC_TIMING3_VALUE;
	u32 DDRC_TIMING4_VALUE;
	u32 DDRC_TIMING5_VALUE;
	u32 DDRC_AUTOSR_CNT_VALUE;
	u32 DDRC_AUTOSR_EN_VALUE;
	u32 DDRC_HREGPRO_VALUE;
	u32 DDRC_PREGPRO_VALUE;
	u32 DDRC_CGUC0_VALUE;
	u32 DDRC_CGUC1_VALUE;
	u32 DDRP_CL_VALUE;
	u32 DDRP_CWL_VALUE;
	u32 DDR_MR0_VALUE;
	u32 DDR_MR1_VALUE;
	u32 DDR_MR2_VALUE;
	u32 DDR_MR3_VALUE;
	u32 ram_mib;
	u32 config_sys_apll_freq;
	u32 config_sys_apll_mnod;
	u32 config_sys_mpll_freq;
	u32 config_sys_mpll_mnod;
	u32 config_sys_mem_freq;
	u32 config_sys_cpccr_sel;
	u32 config_sys_ahb1cpccr_sel;
	u32 config_ddr_dw32;
	u32 array[5];
};

#define A1_CHIP_A1N	0x1111
#define A1_CHIP_A1X	0x2222
#define A1_CHIP_A1L	0x3333
#define A1_CHIP_A1A	0x4444
#define A1_CHIP_A1NT	0x5555

extern const struct a1_ddr_params *pddr_params;

/* The package code in the eFuse */
unsigned short a1_chip_type(void);
/* Point pddr_params at the chip's values; false for a chip with none */
bool a1_params_init(void);

#endif

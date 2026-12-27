/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Ingenic A1 hardware set-up, from the A1 SDK 1.7.0 U-Boot (isvp_a1.h)
 *
 * Copyright (c) 2020 Ingenic Semiconductor Co.,Ltd
 */

#ifndef __MACH_A1_HW_H
#define __MACH_A1_HW_H

#define CONFIG_K0BASE		0x80000000
#define CONFIG_L1CACHE_SIZE	(32 * 1024)
#define CONFIG_L1CACHELINE_SIZE	32
#define CONFIG_L1CACHE_SETS	128
#define CONFIG_L1CACHE_WAYNUM	8
#define CONFIG_L1CACHE_TAG_MASK	((~(((CONFIG_L1CACHE_SIZE) / (CONFIG_L1CACHE_WAYNUM)) - 1)) & 0x7fffffff)
#define CONFIG_L2CACHE_REG	((*((volatile unsigned int *)(0xb2200060)) >> 10) & 0x7)
#define CONFIG_L2CACHE_SIZE	(CONFIG_L2CACHE_REG ? ((128 << (CONFIG_L2CACHE_REG - 1)) * 1024) : 0)
#define CONFIG_L2CACHE_SETS	128
#define CONFIG_L2CACHELINE_SIZE	64
#define CONFIG_L2CACHE_WAYNUM	8

/* Per package: for ddr_params_creator only */
#if defined(CONFIG_A1N)
#define APLL_1104M
#define DDR_800M
#define CONFIG_DDR_BUSWIDTH_32	0
#define CONFIG_DDR_DW32		0
#define CONFIG_DDR3_W632GU6NG		/* 2 Gb x16 */
#elif defined(CONFIG_A1L)
#define APLL_1104M
#define DDR_800M
#define CONFIG_DDR_BUSWIDTH_32	0
#define CONFIG_DDR_DW32		0
#define CONFIG_DDR3_W631GU6NG		/* 1 Gb x16 */
#elif defined(CONFIG_A1NT)
#define APLL_1104M
#define DDR_700M
#define CONFIG_DDR_BUSWIDTH_32	1
#define CONFIG_DDR_DW32		1
#define CONFIG_DDR3_M15T1G1664A_2C	/* 2 x 1 Gb x16 */
#elif defined(CONFIG_A1X)
#define APLL_1104M
#define DDR_700M
#define CONFIG_DDR_BUSWIDTH_32	1
#define CONFIG_DDR_DW32		1
#define CONFIG_DDR3_W632GU6NG		/* 2 x 2 Gb x16 */
#elif defined(CONFIG_A1A)
#define APLL_1200M
#define DDR_800M
#define CONFIG_DDR_BUSWIDTH_32	1
#define CONFIG_DDR_DW32		1
#define CONFIG_DDR3_M15T8G16512A_2S	/* 2 x 8 Gb x16 */
#endif

#if defined(APLL_1104M)
#define CONFIG_SYS_APLL_FREQ	1104000000
#define CONFIG_SYS_APLL_MNOD	((92 << 20) | (1 << 14) | (2 << 11) | (1 << 8))
#elif defined(APLL_1200M)
#define CONFIG_SYS_APLL_FREQ	1200000000
#define CONFIG_SYS_APLL_MNOD	((100 << 20) | (1 << 14) | (2 << 11) | (1 << 8))
#endif

#if defined(DDR_700M)
#define CONFIG_SYS_MPLL_FREQ	1400000000
#define CONFIG_SYS_MPLL_MNOD	((350 << 20) | (3 << 14) | (2 << 11) | (1 << 8))
#define DIV_PCLK		14
#define DIV_H2			7
#define DIV_H0			6
#elif defined(DDR_800M)
#define CONFIG_SYS_MPLL_FREQ	1608000000
#define CONFIG_SYS_MPLL_MNOD	((134 << 20) | (1 << 14) | (2 << 11) | (1 << 8))
#define DIV_PCLK		16
#define DIV_H2			8
#define DIV_H0			6
#endif

#define CONFIG_SYS_MEM_FREQ	(CONFIG_SYS_MPLL_FREQ / 2)

#define CONFIG_SYS_VPLL_FREQ	1200000000
#define CONFIG_SYS_VPLL_MNOD	((100 << 20) | (1 << 14) | (2 << 11) | (1 << 8))
#define CONFIG_SYS_EPLL_FREQ	1500000000
#define CONFIG_SYS_EPLL_MNOD	((125 << 20) | (1 << 14) | (2 << 11) | (1 << 8))

#define SEL_SCLKA		2
#define SEL_CPU			1
#define SEL_H0			2
#define SEL_H1			3
#define SEL_H2			2
#define DIV_L2			3
#define DIV_CPU			1
#define CONFIG_SYS_CPCCR_SEL	(((SEL_SCLKA & 3) << 30) | \
				 ((SEL_CPU & 3) << 28) | \
				 ((SEL_H0 & 3) << 26) | \
				 ((SEL_H2 & 3) << 24) | \
				 (((DIV_PCLK - 1) & 0xf) << 16) | \
				 (((DIV_H2 - 1) & 0xf) << 12) | \
				 (((DIV_H0 - 1) & 0xf) << 8) | \
				 (((DIV_L2 - 1) & 0xf) << 4) | \
				 (((DIV_CPU - 1) & 0xf) << 0))
#define DIV_H1			(CONFIG_SYS_EPLL_FREQ / 500000000)
#define CONFIG_SYS_AHB1CPCCR_SEL (((DIV_H1 - 1) & 0xf) << 4 | (SEL_H1 & 3))

#define CONFIG_CPU_SEL_PLL	APLL
#define CONFIG_DDR_SEL_PLL	MPLL

#define CONFIG_SYS_EXTAL	24000000

#define CONFIG_SYS_DCACHELINE_SIZE	CONFIG_L1CACHELINE_SIZE
#define CONFIG_SYS_DCACHE_WAYS		CONFIG_L1CACHE_WAYNUM
#define CONFIG_SYS_ICACHELINE_SIZE	CONFIG_L1CACHELINE_SIZE
#define CONFIG_SYS_ICACHE_WAYS		CONFIG_L1CACHE_WAYNUM
#define CONFIG_SYS_CACHELINE_SIZE	CONFIG_L1CACHELINE_SIZE
#define CONFIG_BOARD_L2CACHE
#define CONFIG_SYS_L2CACHE_SIZE		CONFIG_L2CACHE_SIZE
#define CONFIG_SYS_L2CACHELINE_SIZE	CONFIG_L2CACHELINE_SIZE
#define CONFIG_SYS_L2CACHE_WAYS		CONFIG_L2CACHE_WAYNUM

/* UART1 is the console */
#define CONFIG_SYS_UART_INDEX		1
#define CONFIG_SYS_UART_CONTROLLER_STEP	0x1000

#define CONFIG_DDR_CHIP_ODT
#define CONFIG_DDR_CS0			1
#define CONFIG_DDR_CS1			0
/* The drive strength and the ODT come from ddr3_param_t at run time */
#define CONFIG_OPEN_KGD_DRIVER_STRENGTH
#define CONFIG_DDR_DRIVER_OUT_STRENGTH_1 0
#define CONFIG_DDR_DRIVER_OUT_STRENGTH_0 0
#define CONFIG_OPEN_KGD_ODT
#define CONFIG_DDR_CHIP_ODT_VAL
#define CONFIG_DDR_CHIP_ODT_VAL_RTT_NOM_9 0
#define CONFIG_DDR_CHIP_ODT_VAL_RTT_NOM_6 0
#define CONFIG_DDR_CHIP_ODT_VAL_RTT_NOM_2 0
#define CONFIG_DDR_CHIP_ODT_VAL_RTT_WR	0
#define CONFIG_DDR_PHY_IMPEDANCE	40
#define CONFIG_DDR_PHY_ODT_IMPEDANCE	120
#define CONFIG_DDR_HARDWARE_TRAINING
#define CONFIG_DDR_AUTO_SELF_REFRESH_CNT 257

/* The flash is on SFC0, port C; MSC0 on port B, 4 bits */
#define CONFIG_JZ_SFC
#define CONFIG_JZ_SFC0_PC
#define CONFIG_SFC_MIN_ALIGN		0x1000
#ifdef CONFIG_INGENIC_SPI_NAND
#define CONFIG_SFC_NAND_RATE		50000000
#define CONFIG_SPI_NAND_BPP		(2048 + 64)
#define CONFIG_SPI_NAND_PPB		64
#define CONFIG_SPI_STANDARD
#endif
#define CONFIG_JZ_MMC_SPLMSC		0
#define CONFIG_JZ_MMC_MSC0_PB_4BIT

#define CONFIG_SYS_OST_FREQ		12500000

#endif /* __MACH_A1_HW_H */

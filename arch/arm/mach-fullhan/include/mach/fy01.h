/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Molchip FY01 (MC6630, MC6830). Names and bits are those of the MC6630
 * SDK's U-Boot, mach/molchip_fy01.h.
 */
#ifndef __ASM_ARCH_FY01_H
#define __ASM_ARCH_FY01_H

#include <linux/bitops.h>

#define FY_DDR_BASE		0x80000000

/* AP_AHB: clocks, resets, CPU control */
#define FY_AP_AHB_BASE		0x10000000
#define FY_AHB_CLK		(FY_AP_AHB_BASE + 0x00)
#define  FY_AHB_GMAC_IF_MASK	(7 << 16)
#define  FY_AHB_GMAC_IF_RMII	(3 << 16)
#define  FY_AHB_GMAC_IF_RGMII	(4 << 16)
#define  FY_AHB_CKG_SPIC	BIT(15)
#define  FY_AHB_CKG_USB(n)	BIT(10 + (n))
#define  FY_AHB_CKG_SPIC_SSI	BIT(8)
#define  FY_AHB_CKG_GMAC	BIT(7)
#define FY_CPU_CORE		(FY_AP_AHB_BASE + 0x40)
#define  FY_CPU_CNT_EN		BIT(2)		/* the generic timer's counter */
#define FY_AHB_RST		(FY_AP_AHB_BASE + 0x44)
#define  FY_AHB_RST_SPIC	BIT(10)
#define  FY_AHB_RST_USB_AHB(n)	BIT(6 + (n))
#define  FY_AHB_RST_USB_UTMI(n)	BIT(4 + (n))
#define  FY_AHB_RST_USB(n)	BIT(2 + (n))
#define FY_AHB_USB_BIST(n)	(FY_AP_AHB_BASE + 0x7c + 0xc * (n))

/* AP_APB */
#define FY_AP_APB_BASE		0x18000000
#define FY_APB_CLK		(FY_AP_APB_BASE + 0x00)
#define  FY_APB_CKG_GMAC_CSR	BIT(17)
#define  FY_APB_CKG_UART0	BIT(10)
#define  FY_APB_CKG_WDT		BIT(7)
#define  FY_APB_CKG_SYST	BIT(0)
#define FY_APB_BUS_CLK		(FY_AP_APB_BASE + 0x04)
#define  FY_APB_BUS_SPIC	BIT(19)
#define  FY_APB_BUS_UART0	BIT(6)
#define  FY_APB_BUS_WDT		BIT(4)
#define  FY_APB_BUS_SYST	BIT(0)
#define FY_APB_GMAC		(FY_AP_APB_BASE + 0x0c)
#define  FY_GMAC_RGMII		0x1
#define  FY_GMAC_RMII		0x4
#define FY_APB_CHIP_ID		(FY_AP_APB_BASE + 0x10)	/* software fills it */
#define FY_APB_14		(FY_AP_APB_BASE + 0x14)	/* the SDK's uart_init() sets it to 1 */

/* The mask ROM's own ID word; the kernel's USB PHY driver goes by a copy */
#define FY_ROM_CHIP_ID		0x00000194

#define FY_CLK_SPIC_SEL		0x19f00230

/* Top control and the analogue blocks */
#define FY_STRAP		0x28000074
#define  FY_STRAP_NAND		BIT(1)
#define FY_ANA_CTRL		0x28000064
#define  FY_ANA_EXT_PHY_RESET	BIT(5)
#define  FY_ANA_EXT_PHY_PINS	BIT(6)
#define FY_EPHY_REF		0x280000b8
#define FY_PAD_G2_FUNC(n)	(0x282000d4 + 4 * (n))
#define  FY_PAD_G2_RGMII	3
#define FY_PAD_G2_REG(n)	(0x34400000 + 4 * (n))
#define FY_ANA_BASE		0x28500000
#define FY_ANA_USB_CFG		(FY_ANA_BASE + 0x48)
#define FY_ANA_USB_PARA(n)	(FY_ANA_BASE + 0x5c + 0xc * (n))
#define FY_ANA_USB_PHY(n)	(FY_ANA_BASE + 0x60 + 0xc * (n))
#define FY_ANA_USB_DIG(n)	(FY_ANA_BASE + 0x64 + 0xc * (n))
#define FY_ANA_EPHY_CLK		(FY_ANA_BASE + 0x90)
#define  FY_EPHY_CLK_EN		BIT(11)

/* Counts milliseconds, from the 24 MHz crystal */
#define FY_SYSTIMER		0x1a700004

/* The watchdog, an SP805's registers with one bit more */
#define FY_WDT_LOAD		0x1a900000
#define FY_WDT_CTRL		0x1a900004
#define  FY_WDT_RUN		BIT(1)
#define  FY_WDT_NEW		BIT(2)
#define  FY_WDT_RESET		BIT(3)

#ifndef __ASSEMBLY__
void fy_ephy_clk_reset(void);
void fy_spic_init(void);
#endif

#endif

/*
 * Hi3521A / Hi3520DV300 register map (one die, Cortex-A7).
 *
 * The vendor's arch-hi3521a/platform.h (Hi3521A SDK V1.0.5.0, U-Boot
 * 2010.06), with the names this tree's shared code expects (the
 * hi3536c/hi3536dv100 ones) added for the same registers. Offsets and
 * fields as the Hi3521A/Hi3520DV300 data sheet (Issue 02) gives them.
 */
#ifndef __HI_CHIP_REGS_H__
#define __HI_CHIP_REGS_H__

#define RAM_START_ADRS			0x04010500

#define FMC_REG_BASE			0x10000000
#define HIUSB_OHCI_BASE			0x10030000
#define GSF_REG_BASE			0x100a0000

/* -------------------------------------------------------------------- */
#define TIMER0_REG_BASE			0x12000000
#define TIMER1_REG_BASE			0x12000020
#define TIMER2_REG_BASE			0x12010000
#define TIMER3_REG_BASE			0x12010020
#define TIMER4_REG_BASE			0x12020000
#define TIMER5_REG_BASE			0x12020020
#define TIMER6_REG_BASE			0x12030000
#define TIMER7_REG_BASE			0x12030020
#define REG_TIMER_RELOAD		0x0
#define REG_TIMER_VALUE			0x4
#define REG_TIMER_CONTROL		0x8

/* -------------------------------------------------------------------- */
/* Clock and Reset Generator */
/* -------------------------------------------------------------------- */
#define CRG_REG_BASE			0x12040000
#define REG_CRG13			0x34	/* SoC/DDR clocks */
#define PERI_CRG13			REG_CRG13
#define PERI_CRG14			0x38	/* HDMI TX */
#define PERI_CRG21			0x54	/* JPGD */
#define PERI_CRG28			0x70	/* USB */
#define FMC_CRG29			0x74
#define PERI_CRG30			0x78	/* GSF/GMAC */
#define PERI_CRG33			0x84	/* APB peripherals, UART clock */
#define PERI_CRG35			0x8c	/* GMAC interface */

/* PERI_CRG13 bus_cksel[13:12]: the SYS AXI clock */
#define GET_SYS_AXI_CKSEL(_reg)		(((_reg) >> 12) & 0x3)
#define SYS_AXI_CLK_XTAL		0
#define SYS_AXI_CLK_250M		1
#define SYS_AXI_CLK_202M5		2

/* PERI_CRG33 uart_cksel[19:18] */
#define REG_UART_CRG			PERI_CRG33
#define UART_CKSEL_MASK			(0x3 << 18)
#define UART_CKSEL_24M			(0x2 << 18)
#define UART_CLK_SEL_MASK		UART_CKSEL_MASK

/* PERI_CRG29 FMC */
#define REG_FMC_CRG			FMC_CRG29
#define FMC_CLK_SEL(_clk)		(((_clk) & 0x3) << 2)
#define GET_FMC_CLK_TYPE(_reg)		(((_reg) >> 2) & 0x3)
#define get_fmc_clk_type(_reg)		GET_FMC_CLK_TYPE(_reg)
#define FMC_CLK_SEL_MASK		(0x3 << 2)
#define FMC_CLK_24M			0
#define FMC_CLK_83M			1
#define FMC_CLK_150M			2
#define FMC_CLK_ENABLE			(0x1 << 1)
#define FMC_SOFT_RST_REQ		(0x1 << 0)

/* PERI_CRG30 GSF/GMAC (one port), PERI_CRG35 its interface mode */
#define REG_ETH_CRG			PERI_CRG30
#define REG_ETH_MAC_IF			PERI_CRG35

/* -------------------------------------------------------------------- */
/* System Control */
/* -------------------------------------------------------------------- */
#define SYS_CTRL_REG_BASE		0x12050000
#define REG_BASE_SCTL			SYS_CTRL_REG_BASE
#define REG_SC_CTRL			0x0000
/* timeren<n>ov, bits 16, 18 .. 30: timer n from the bus clock / 4, not 3 MHz */
#define SC_CTRL_TIMER0_CLK_SEL(_clk)	(((_clk) & 0x1) << 16)
#define TIMER0_CLK_SEL_MASK		(0x1 << 16)
#define SC_CTRL_TIMERS_BUS_CLK		0x55550000
#define TIMER_CLK_3M			0
#define TIMER_CLK_BUS			1
#define SC_CTRL_REMAP_CLEAR		(0x1 << 8)
#define REG_SC_SYSRES			0x0004
#define REG_SC_GEN0			0x0138
#define REG_SC_GEN1			0x013c
#define REG_SC_GEN2			0x0140
#define REG_SC_GEN3			0x0144
#define REG_SC_GEN4			0x0148

/* System status: bit[8] 0 SPI NOR, 1 SPI NAND; on NOR bit[7] 4-byte mode */
#define REG_SYSSTAT			0x008c
#define GET_SPI_DEVICE_TYPE(_reg)	(((_reg) >> 8) & 0x1)
#define GET_SPI_NOR_ADDR_MODE(_reg)	(((_reg) >> 7) & 0x1)
#define get_spi_device_type(_reg)	GET_SPI_DEVICE_TYPE(_reg)
#define get_spi_nor_addr_mode(_reg)	GET_SPI_NOR_ADDR_MODE(_reg)
#define GET_SYS_BOOT_MODE(_reg)		(((_reg) >> 8) & 0x1)
#define BOOT_FROM_SPI_NOR		0
#define BOOT_FROM_SPI_NAND		1

/* -------------------------------------------------------------------- */
#define WDG_REG_BASE			0x12070000
#define UART0_REG_BASE			0x12080000
#define UART1_REG_BASE			0x12090000
#define UART2_REG_BASE			0x120A0000
#define RTC_REG_BASE			0x120B0000
#define PMC_REG_BASE			0x120E0000
#define IO_CONFIG_REG_BASE		0x120F0000
#define DDRC0_REG_BASE			0x12110000
#define MISC_REG_BASE			0x12120000
#define IR_REG_BASE			0x12140000
#define GPIO0_REG_BASE			0x12150000
#define GPIO1_REG_BASE			0x12160000
#define GPIO2_REG_BASE			0x12170000
#define GPIO3_REG_BASE			0x12180000
#define GPIO4_REG_BASE			0x12190000
#define GPIO5_REG_BASE			0x121A0000
#define GPIO6_REG_BASE			0x121B0000
#define GPIO7_REG_BASE			0x121C0000
#define GPIO8_REG_BASE			0x121D0000
#define GPIO9_REG_BASE			0x121E0000
#define GPIO10_REG_BASE			0x121F0000
#define GPIO11_REG_BASE			0x12200000
#define GPIO12_REG_BASE			0x12210000
#define GPIO13_REG_BASE			0x12220000
#define FMC_MEM_BASE			0x14000000
#define DDR_MEM_BASE			0x80000000

/* USB 2.0: PERI_CRG28 resets and clock, MISC's PERI_USB/USB PHY controls */
#define REG_USB2_CTRL			PERI_CRG28
#define MISC_CTRL20			0x0050
#define MISC_CTRL21			0x0054
#define REG_USB2_CTRL0			MISC_CTRL20
#define REG_USB2_CTRL1			MISC_CTRL21

/********** Communication Register and flag used by bootrom *************/
#define REG_START_FLAG			(SYS_CTRL_REG_BASE + REG_SC_GEN1)
#define CONFIG_START_MAGIC		(0x444f574e)

/*-----------------------------------------------------------------------
 * DDR Training
 * ----------------------------------------------------------------------*/
#define STACK_TRAINING			0x04014000
#define _HI3521A_V100			(0x003521a100LL)
#define _HI3521A_MASK			(0xFFFFFFFFFFLL)

#endif /* End of __HI_CHIP_REGS_H__ */

/*
 * HIGMAC (one port): PERI_CRG30's bits as the vendor's higmacv300 ctrl.h
 * names them for this die (soft reset 0, clock 1, MAC_IF reset 2 and clock
 * 3, RMII pad clock 4, external PHY reset 5, PHY clock 6 set = 25 MHz);
 * the MAC_IF mode goes to PERI_CRG35, not into the GSF block.
 */
#define HIGMAC_MACIF0_CTRL		(CRG_REG_BASE + REG_ETH_MAC_IF)
#define HIGMAC_DUAL_MAC_CRF_ACK_TH	(HIGMAC0_IOBASE + 0x3004)
#define BIT_GMAC0_RST			BIT(0)
#define BIT_GMAC0_CLK_EN		BIT(1)
#define BIT_MACIF0_RST			BIT(2)
#define BIT_GMACIF0_CLK_EN		BIT(3)
#define BIT_RMII0_CLKSEL_PAD		BIT(4)
#define BIT_EXT_PHY0_RST		BIT(5)
#define BIT_EXT_PHY0_CLK_SELECT		BIT(6)
#define PHY0_CLK_25M			BIT_EXT_PHY0_CLK_SELECT
#define PHY0_CLK_50M			0
#define GMAC_AT_LEAST_2PORT		0

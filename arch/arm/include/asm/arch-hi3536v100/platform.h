/*
 * Hi3536 V100 (Cortex-A17 + Cortex-A7) register map, from the Hi3536
 * SDK V2.0.2.0 U-Boot 2010.06 (arch/arm/include/asm/arch-hi3536).
 */
#ifndef __HI_CHIP_REGS_H__
#define __HI_CHIP_REGS_H__

#define DDR_MEM_BASE			0x40000000
#define PCIE_MEM_BASE			0x30000000
#define PCIE_CFG_BASE			0x20000000
#define PCIE_REG_BASE			0x1F000000
#define NAND_MEM_BASE			0x16000000
#define SFC_MEM_BASE			0x15000000
#define SPI_NAND_MEM_BASE		0x14000000

/* -------------------------------------------------------------------- */
#define NANDC_REG_BASE			0x10000000
#define SFC_REG_BASE			0x10010000
#define SFC_ADDR_MODE_REG		0x8c
#define SPI_NAND_REG_BASE		0x10020000
#define SDIO0_BASE_REG			0x10080000
#define SDIO1_BASE_REG			0x10090000
#define USB20HOST2_EHCI_REG_BASE	0x100A0000
#define USB20HOST1_EHCI_REG_BASE	0x100B0000
#define HIUSB_OHCI_BASE			0x10030000
#define USB3_XHCI_REG_BASE		0x11040000

/* STMMAC (Synopsys GMAC with the TNK TOE wrapper) */
#define STMMAC_REG_BASE			0x11020000

/* -------------------------------------------------------------------- */
#define TIMER0_REG_BASE			0x12000000
#define TIMER1_REG_BASE			0x12000020
#define TIMER2_REG_BASE			0x12010000
#define TIMER3_REG_BASE			0x12010020

#define REG_TIMER_RELOAD		0x0
#define REG_TIMER_VALUE			0x4
#define REG_TIMER_CONTROL		0x8

/* -------------------------------------------------------------------- */
/* Clock and Reset Generator */
#define CRG_REG_BASE			0x12040000
/* CRG12: A17/AXI clock scale; [1:0] = 1: 300 MHz, 2: 250 MHz, 3: 200 MHz */
#define REG_CRG12_OFFSET		(CRG_REG_BASE + 0x30)
#define PERI_CRG57			0xe4
#define UART_CKSEL_APB			(1 << 19)
#define REG_ETH_CRG			0xcc
#define EFUSE_CTRL_CRG			0xd8

/* -------------------------------------------------------------------- */
/* System Control */
#define SYS_CTRL_REG_BASE		0x12050000
#define REG_BASE_SCTL			SYS_CTRL_REG_BASE

#define REG_SC_CTRL			0x0000
#define REG_SC_SYSRES			0x0004
#define REG_SYSSTAT			0x008c
#define REG_SC_GEN20			0x0090
#define PERIPHCTRL24			0x0094
#define REG_SC_GEN0			0x0138
#define REG_SC_GEN1			0x013c
#define REG_SC_GEN2			0x0140
#define REG_SC_GEN3			0x0144
#define REG_SC_GEN4			0x0148

/* SYSSTAT[5:4]: the boot device strap */
#define GET_SYS_BOOT_MODE(_reg)		(((_reg) >> 4) & 0x3)
#define BOOT_FROM_SPI_NOR		0
#define BOOT_FROM_SPI_NAND		1
#define BOOT_FROM_NAND			2
#define BOOT_FROM_EMMC			3
#define BOOT_FROM_DDR			3
#define NORMAL_BOOTMODE_OFFSET		9
#define NORMAL_BOOTMODE_MASK		3

/* -------------------------------------------------------------------- */
#define WDG_REG_BASE			0x12070000
#define UART0_REG_BASE			0x12080000
#define UART1_REG_BASE			0x12090000
#define UART2_REG_BASE			0x120A0000
#define UART3_REG_BASE			0x120B0000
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
#define GPIO14_REG_BASE			0x12230000
#define GPIO15_REG_BASE			0x12240000
#define EFUSE_REG_BASE			0x12300000
#define EFUSE_DATA_SEL			0x28
#define RTC_REG_BASE			0x12310000

/* -------------------------------------------------------------------- */
#define RAM_START_ADRS			0x04010c00

/* Communication register and flag used by the boot ROM */
#define REG_START_FLAG			(SYS_CTRL_REG_BASE + REG_SC_GEN1)
#define CONFIG_START_MAGIC		(0x444f574e)

/* -------------------------------------------------------------------- */
/* DDR training */
#define STACK_TRAINING			0x0401e000
#define _HI3536_V100			(0x0035360100LL)
#define _HI3536_MASK			(0xFFFFFFFFFFLL)

#endif /* __HI_CHIP_REGS_H__ */

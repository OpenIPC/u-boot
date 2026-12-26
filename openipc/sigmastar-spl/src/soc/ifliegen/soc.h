/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_H
#define SOC_H

#define SOC_NAME	"ifliegen"
#define SOC_IPL_HEADER	0x20
#define SOC_CPU_MODE	0x13

/* 6 MHz generic timer; the PIU timer 0030.10 is not started by this loader */
#define SOC_ARCH_TIMER	6

/* flash chip table of "NRIF" records */
#define SOC_NOR_NRI
#define SOC_QSPI_HOLD
#define SOC_NO_MIU_FLUSH

/* no fuse service at image offset 0x20 */
#define SOC_SMC_SERVICE

/* signed U-Boot: a uImage called "sbot" with the real one and its signature inside */
#define SOC_SBOT_IMAGE
#define SOC_AUTH_SIG	auth_sig_len()
#ifndef __ASSEMBLER__
unsigned int auth_sig_len(void);
#endif
/* the secure monitor sits at 0x23FE0000, above U-Boot */
#define UBOOT_MAX	0x1DF000

#define SOC_KEY_FUSE	REG(EFUSE, 0x1E)
#define SOC_KEY_RSA4096	0x10
#define SOC_KEY_EC	0x20

/* the RSA engine's memory is laid out for 4096 bits */
#define SOC_RSA_WIDE

#define SOC_FSP		0x100D
#define SOC_QSPI	0x100E
#define SOC_NOR_UBOOT	0x24000
#define SOC_NOR_CUST	0x16000
#define SOC_CUST_ADDR	0x22400000u

#define SOC_NAND_PARTS		NAND_PARTS_SNIF
#define SOC_NAND_SOFT_CS	1
#define SOC_NAND_UBOOT		4
#define SOC_NAND_UBOOT2		4
#define SOC_NAND_CUST		2
#define SOC_NAND_CUST2		2

#define PMPOR		0x0006
#define PM_SLEEP	0x000E
#define PM_SAR		0x0014
#define WDT		0x0030
#define WDT_HZ		12000000u
#define PM_POR		REG(0x0006, 0x01)
#define WDT_CLEAR		REG(WDT, 0x02)
#define CHIP_REVISION		REG(0x001E, 0x67)
#define FLASH_RESET		REG(0x003F, 0x1D)
#define CHIP_RESET		REG(0x000E, 0x2E)
#define CHIP_RESET_KEY		0x79
#define PM_MODE		0x0031
#define PM_RTC		0x0034
#define DIDKEY		0x0038
#define BDMA0		0x1002
#define MAILBOX		0x1004
#define MIU_ANA		0x1010
#define MIU_ANA2	0x1011
#define MIU_DIG		0x1012
#define MIU_DIG2	0x1013
#define QSPI_PAD	0x1015
#define CHIPTOP		0x101E
#define CORNER		0x101F
#define L3BRIDGE	0x1022
#define EFUSE		0x1023
#define MIUPLL		0x1031
#define CPUPLL		0x1032
#define FLASH_CLK	0x1016
#define CLKGEN		0x1038
#define FLASH_PLL	0x1039
#define URDMA		0x1107
#define SOC_UART_DMA	URDMA
#define UART0		0x1108
#define XTAL_ATOP	0x111B
#define TZMISC		0x11FE
#define UPLL0		0x1420
#define UTMI0		0x1421
#define MIU_ANA_HI	0x164A
#define DDR_SIZE	0x1659
#define BIST		0x1668

#endif

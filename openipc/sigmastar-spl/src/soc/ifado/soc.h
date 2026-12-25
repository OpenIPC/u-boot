/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_H
#define SOC_H

#define SOC_NAME	"ifado"
#define SOC_IPL_HEADER	0x20
#define SOC_CPU_MODE	0x13

/* 6 MHz generic timer; the PIU timer 0030.10 is not started by this loader */
#define SOC_ARCH_TIMER	6

/* flash chip table of "NRIF" records */
#define SOC_NOR_NRI
#define SOC_QSPI_HOLD
#define SOC_NO_MIU_FLUSH

/* fuse service by SMC, there is none at image offset 0x20 */
#define SOC_SMC_SERVICE

/* signed U-Boot: a uImage called "sbot" with the real one and its signature inside */
#define SOC_SBOT_IMAGE
#define SOC_AUTH_SIG	auth_sig_len()
#define SOC_KEY_FUSE	REG(CORNER, 0x70)
#define SOC_KEY_RSA4096	0x8000
#ifndef __ASSEMBLER__
unsigned int auth_sig_len(void);
#endif

#define SOC_FSP		0x0016
#define SOC_QSPI	0x0017
#define SOC_NOR_UBOOT	0x20000
#define SOC_NOR_CUST	0x10000
#define SOC_CUST_ADDR	0x22400000u

#define SOC_NAND_PARTS		NAND_PARTS_SNIF
#define SOC_NAND_SOFT_CS	1

#define PMPOR		0x0006
#define PM_SLEEP	0x000E
#define PM_SAR		0x0014
#define CORNER		0x0022
#define EFUSE		0x0023
#define WDT		0x0030
#define PM_RTC		0x0034
#define DIDKEY		0x0038
#define BDMA0		0x1002
#define MAILBOX		0x1004
#define MIU_ANA		0x1010
#define MIU_ANA2	0x1011
#define MIU_DIG		0x1012
#define MIU_DIG2	0x1013
#define CHIPTOP		0x101E
#define L3BRIDGE	0x1022
#define MIUPLL		0x1031
#define CPUPLL		0x1032
#define CLKGEN		0x1038
#define UART0		0x1108
#define XTAL_ATOP	0x111B
#define IMI_TOP		0x1121
#define TZMISC		0x11FE
#define UPLL0		0x1420
#define UTMI0		0x1421
#define MIU_PA		0x1610

#endif

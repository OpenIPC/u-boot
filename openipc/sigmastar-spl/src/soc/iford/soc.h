/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_H
#define SOC_H

#define SOC_NAME	"iford"
#define SOC_IPL_HEADER	0x20
#define SOC_CPU_MODE	0x16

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
#ifndef __ASSEMBLER__
unsigned int auth_sig_len(void);
#endif

#define SOC_FSP		0x100D
#define SOC_QSPI	0x100E
#define SOC_NOR_UBOOT	0x1F000
#define SOC_NOR_CUST	0x18000
#define SOC_CUST_ADDR	0x22400000u

#define SOC_NAND_PARTS		NAND_PARTS_SNIF
#define SOC_NAND_SOFT_CS	1

#define PMPOR		0x0006
#define PM_SLEEP	0x000E
#define PM_SAR		0x0014
#define PM_SAR2		0x0015
#define WDT		0x0030
#define PM_VID		0x003F
#define PM_RTC		0x0034
#define DIDKEY		0x0038
#define PM_MODE		0x0031
#define BDMA0		0x1002
#define MAILBOX		0x1004
#define QSPI_PAD	0x1015
#define EMI		0x1012
#define CHIPTOP		0x101E
#define CORNER		0x101F
#define CPU_WAKE	0x1020
#define L3BRIDGE	0x1022
#define EFUSE		0x1023
#define MIUPLL		0x1031
#define CPUPLL		0x1032
#define CLKGEN		0x1038
#define FCIE_SYNTH	0x1039
#define UART0		0x1108
#define XTAL_ATOP	0x111B
#define IMI_TOP		0x1121
#define TZMISC		0x11FE
#define UPLL1		0x141E
#define UPLL0		0x1420
#define UTMI0		0x1421
#define DDR_CTL		0x1613
#define MIU_ANA2	0x1011
#define DDR_PHY		0x1647
#define DDR_PHASE	0x1648
#define DDR_COARSE	0x1649
#define DDR_PHY2	0x164A
#define DDR_SIZE	0x1659

#define SOC_KEY_FUSE	REG(CORNER, 0x70)
#define SOC_KEY_RSA4096	0x8000
/* the RSA engine's memory is laid out for 4096 bits */
#define SOC_RSA_WIDE

#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_H
#define SOC_H

#define SOC_NAME	"infinity6c"
#define SOC_IPL_HEADER	0x30
/* Monitor mode: what GICv3 needs and U-Boot is entered in; 0x13 is SVC */
#define SOC_CPU_MODE	0x16

#if CFG_NAND
#define SOC_NAND_SOFT_CS	1
#define SOC_NAND_PARTS		NAND_PARTS_SNI
#define SOC_NAND_TABLE		0xA0018000u
#define SOC_NAND_UBOOT		16
#define SOC_NAND_UBOOT2		30
#define SOC_NAND_CUST		13
#define SOC_NAND_CUST2		27
#define SOC_NAND_FCIE		0x1410
#define SOC_CUST_ADDR		0x23400000u
#endif

#define SOC_FSP		0x0016
#define SOC_QSPI	0x0017
#define SOC_NOR_UBOOT	0x20000
#define SOC_NOR_CUST	0x10000

#define L3BRIDGE	0x1022
#define BDMA0		0x1002
#define PM_CLKGEN	0x000E
#define PM_RTC		0x0034
#define MAILBOX		0x1004
#define CHIPTOP		0x101E
#define CORNER		0x101F
#define CPUPLL		0x1032
#define EFUSE		0x1023
#define MIUPLL		0x1031
#define CLKGEN		0x1038
#define MIU_ANA		0x1010
#define MIU_ANA2	0x1011
#define MIU_DIG		0x1012
#define MIU_DIG2	0x1013
#define UART0		0x1108

#endif

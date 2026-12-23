/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_H
#define SOC_H

#define SOC_NAME	"infinity6e"
#define SOC_CPU_MODE	0x13
#define SOC_SMP_ACTLR
#define SOC_SERVICE_ALIGN	16
#define SOC_CUST_SUM32
#define SOC_SIGN_BODY
#define SOC_SIGN_UNPADDED

#define SOC_FSP		0x100D
#define SOC_QSPI	0x100E
#define SOC_NOR_UBOOT	0x20000
#define SOC_NOR_CUST	0x10000
#define SOC_NOR_SETUP	nor_setup

#define PM_WDT		0x0006
#define PM_CLKGEN	0x000E
#define PM_SAR		0x0014
#define PM_PAD		0x003F
#define PM_RTC		0x0034
#define PM_UART		0x0035
#define WDT		0x0030
#define BDMA0		0x1002
#define MAILBOX		0x1004
#define MIU_ANA		0x1010
#define MIU_ANA2	0x1011
#define MIU_DIG		0x1012
#define MIU_DIG2	0x1013
#define EFUSE		0x1018
#define CHIPTOP		0x101E
#define L3BRIDGE	0x1022
#define MIUPLL		0x1031
#define CPUPLL		0x1032
#define CLKGEN		0x1038
#define PADTOP		0x103C
#define UART0		0x1108

#endif

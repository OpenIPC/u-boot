/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_H
#define SOC_H

#define SOC_NAME	"mercury6"
#define SOC_SMP_CPUECTLR
#define SOC_SERVICE_ALIGN	16

#define SOC_FSP		0x0016
#define SOC_QSPI	0x0017
#define SOC_NOR_UBOOT	0x20000
#define SOC_NOR_CUST	0x10000
#define SOC_NOR_SETUP	nor_setup
#define SOC_NOR_HAS_DMA	nor_has_dma
#define SOC_NOR_DMA_FROM	0

#define L3BRIDGE	0x1022
#define BDMA0		0x1002
#define PM_CLKGEN	0x000E
#define PM_TOP		0x001E
#define PM_RTC		0x0034
#define PM_PADS		0x003F
#define MAILBOX		0x1004
#define CHIPTOP		0x101E
#define EFUSE		0x101F
#define CPUPLL		0x1032
#define MIUPLL		0x1031
#define SECONDPLL	0x1035
#define CLKGEN		0x1038
#define MIU_ANA		0x1010
#define MIU_ANA2	0x1011
#define MIU_DIG		0x1012
#define MIU_DIG2	0x1013
#define UART0		0x1108

#endif

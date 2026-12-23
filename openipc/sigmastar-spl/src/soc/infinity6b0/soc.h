/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_H
#define SOC_H

#ifndef SOC_NAME
#define SOC_NAME	"infinity6b0"
/* the UTMI current trim is wider */
#define SOC_UTMI_WIDE	1
/* the vendor's IPL looks for a card, by strap; infinity6b0's has no such code */
#define SOC_SD_STRAPS	0
/* the vendor clocks SPI NAND by its record, up to 108 MHz */
#define SOC_NAND_FAST	1
/* word and low bit of the fuse field that stops a part */
#define SOC_HALT_FUSE	0x05
#define SOC_HALT_BIT	3
#endif
#define SOC_CPU_MODE	0x13
#define SOC_SMP_ACTLR
#define SOC_POST_AT_ENTRY
#define SOC_CUST_SUM32
#define SOC_CUST_OWN_SIGNATURE

/* these chips' IPL has no such service */
#undef CFG_EFUSE_SERVICE
#define CFG_EFUSE_SERVICE	0


#define SOC_FSP		0x0016
#define SOC_QSPI	0x0017
#define SOC_NOR_UBOOT	0x20000
#define SOC_NOR_CUST	0x10000

#define PM_WDT_RST	0x0006
#define PM_CLKGEN	0x000E
#define PM_USB_CTRL	0x000F
#define PM_STATUS	0x0012
#define PM_SAR		0x0014
#define EFUSE		0x0020
#define WDT		0x0030
#define EMAC		0x0033
#define DID		0x0038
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
#define USBC		0x1420
#define UTMI		0x1421

#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_H
#define SOC_H

#define SOC_NAME	"infinity3"
#define SOC_CPU_MODE	0x13
#define SOC_SMP_ACTLR
#define SOC_CUST_SUM32
#define SOC_AUTH_UIMAGE
#define SOC_SIGN_UNPADDED

/* with AUTH: start images marked as encrypted without a signature, as the vendor does */
#ifndef CFG_DECRYPT
#define CFG_DECRYPT		0
#endif

/* these chips' IPL has no such service */
#undef CFG_EFUSE_SERVICE
#define CFG_EFUSE_SERVICE	0

#define SOC_QSPI	0x0017
#define SOC_NOR_UBOOT	0x20000
#define SOC_NOR_CUST	0x10000
#define SOC_NOR_UBOOT2	0x30000
#define SOC_NOR_SETUP	nor_setup
#define SOC_NOR_OWN_READ
#define SOC_MXP_PLACES	0x3000, 0x20000, 0x40000, 0x80000
#define SOC_MXP_BACKUP	"ZBOOT"

#define L3BRIDGE	0x1022
#define PM_CLKGEN	0x000E
#define PM_RESET	0x0012
#define PM_USB_CTRL	0x000F
#define WDT		0x0030
#define EFUSE		0x0020
#define SAR		0x0033
#define DID		0x0038
#define MAILBOX		0x1004
#define CHIPTOP		0x101E
#define PADTOP		0x103C
#define CPUPLL		0x1032
#define MIUPLL		0x1031
#define CLKGEN		0x1038
#define MIU_ANA		0x1010
#define MIU_ANA2	0x1011
#define MIU_DIG		0x1012
#define MIU_DIG2	0x1013
#define UART0		0x1108
#define UTMI0		0x1421
#define UTMI1		0x1429

#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_H
#define SOC_H

#define SOC_NAME	"infinity2m"
#define SOC_CPU_MODE	0x13
#define SOC_CUST_SUM32
#define SOC_CUST_SIG	(2 * AUTH_SIG)
#define SOC_CUST_OWN_SIGNATURE
#define SOC_AUTH_UIMAGE

/* these chips' IPL has no such service */
#undef CFG_EFUSE_SERVICE
#define CFG_EFUSE_SERVICE	0

/* 0: what each package was sold with; 1 SDK, 2 XM, 3 NVR for all of them */
#ifndef CFG_DDR_SET
#define CFG_DDR_SET		0
#endif
#ifndef CFG_BIST
#define CFG_BIST		1
#endif
/* 1000 or 1200 */
#ifndef CFG_CPU_MHZ
#define CFG_CPU_MHZ		1000
#endif
/* read NOR on four wires where the vendor does and the chip is set up for it */
#ifndef CFG_NOR_QUAD
#define CFG_NOR_QUAD		1
#endif
/* with AUTH: 1 decrypts images marked for it, 2 also every one that passed its check */
#ifndef CFG_DECRYPT
#define CFG_DECRYPT		0
#endif

#define SOC_FSP		0x0016
#define SOC_QSPI	0x0017
#define SOC_NAND_RECORD	0xA000A000u
#define SOC_NAND_TABLE	0xA000AA00u
#define SOC_NAND_UBOOT	22
#define SOC_NAND_UBOOT2	28
#define SOC_NAND_HINT	6
#define SOC_NOR_UBOOT	0x20000
#define SOC_NOR_CUST	0x10000
/* where the vendor's images have U-Boot */
#define SOC_NOR_UBOOT2	0x30000
#define SOC_NOR_SETUP	nor_setup
#define SOC_NOR_DMA_ACK
#define SOC_MXP_PLACES	0xC000, 0xF000, 0x20000, 0x40000, 0x80000

#define PM_CLKGEN	0x000E
#define PM_STATUS	0x0012
#define PM_SAR		0x0014
#define EFUSE		0x0020
#define EMAC		0x0033
#define WDT		0x0030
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
#define PADTOP		0x103C
#define UART0		0x1108

#endif

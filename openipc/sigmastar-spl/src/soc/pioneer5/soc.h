/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_H
#define SOC_H

#define SOC_NAME	"pioneer5"
/* secure SVC: EL3 is the boot ROM's, and AArch64 */
#define SOC_CPU_MODE	0x13

#define NANYA_4G_2666		1
#define NANYA_8G_2666		2
#define NANYA_16G_3200		3
#define SAMSUNG_16G_2666	4
#ifndef CFG_DDR_SET
#define CFG_DDR_SET	NANYA_4G_2666
#endif
/* start a TF-A uImage found before U-Boot; 2: one that moves to the address put at its offset 8 */
#ifndef CFG_BL31
#define CFG_BL31	1
#endif
/* load the 8051's firmware that follows U-Boot in the boot partition */
#ifndef CFG_PM51
#define CFG_PM51	0
#endif

#define L3BRIDGE	0x1022
#define BDMA0		0x1002
#define PM_CLKGEN	0x000E
#define PM_RTC		0x0034
#define PMU		0x0014
#define MAILBOX		0x1004
#define CHIPTOP		0x101E
#define CORNER		0x101F
#define EFUSE		0x1023
#define CLKGEN		0x1038
#define MIUPLL		0x1031
#define CPUPLL		0x1032
#define UART0		0x1108

#define SOC_BDMA_CLEARS	1
#define OTP_READ_TICKS	60
#define OTP_READ_MORE	0
#define OTP_WRITE_TICKS	3000

#endif

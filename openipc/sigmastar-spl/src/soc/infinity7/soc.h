/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_H
#define SOC_H

#define SOC_NAME	"infinity7"
/* secure SVC: EL3 is the boot ROM's, and AArch64 */
#define SOC_CPU_MODE	0x13

#define DDR4_3200	1
#define LPDDR4_3733	2
#ifndef CFG_DDR_SET
#define CFG_DDR_SET	DDR4_3200
#endif
/* switch off the blocks that a fuse disables */
#ifndef CFG_DISABLED_OFF
#define CFG_DISABLED_OFF	1
#endif
/* start a TF-A uImage found before U-Boot in the boot partition */
#ifndef CFG_BL31
#define CFG_BL31	1
#endif

#define L3BRIDGE	0x1022
#define BDMA0		0x1002
#define PM_CLKGEN	0x000E
#define PM_RTC		0x0034
#define PMU		0x0014
#define MAILBOX		0x1004
#define CHIPTOP		0x101E
#define CORNER		0x101F
#define CLKGEN		0x1038
#define CLKGEN2		0x103F
#define MIUPLL		0x1031
#define CPUPLL		0x1032
#define SYSPLL		0x103B
#define UART0		0x1108

#define SOC_BDMA_CLEARS	0
#define OTP_READ_TICKS	24
#define OTP_READ_MORE	6000
#define OTP_WRITE_TICKS	12000

#endif

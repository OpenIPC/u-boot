/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CONFIG_H
#define CONFIG_H

#ifndef SPL_VERSION
#define SPL_VERSION		"unknown"
#endif

/* progress codes in 1004.00-02 */
#ifndef CFG_POST_CODES
#define CFG_POST_CODES		1
#endif
/* boot times for U-Boot and the kernel, at 0xA000F000 */
#ifndef CFG_BOOT_TIMES
#define CFG_BOOT_TIMES		1
#endif
#ifndef CFG_RESET_CAUSE
#define CFG_RESET_CAUSE		1
#endif
/* halt on parts with fused-off blocks */
#ifndef CFG_DISABLED_HALT
#define CFG_DISABLED_HALT	0
#endif
/* per-chip flash table: clock, read command, quad enable, unlock */
#ifndef CFG_FLASH_TABLE
#define CFG_FLASH_TABLE		1
#endif
/* store the table entry of a newly found chip: erases and writes flash */
#ifndef CFG_FLASH_TABLE_UPDATE
#define CFG_FLASH_TABLE_UPDATE	0
#endif
#ifndef CFG_FLASH_STATUS
#define CFG_FLASH_STATUS	0
#endif
/* partition table; without it, or without this, U-Boot is at 0x20000 */
#ifndef CFG_PARTS
#define CFG_PARTS		1
#endif
/* boot from SPI NAND */
#ifndef CFG_NAND
#define CFG_NAND		0
#endif
/* boot from an SD card where the straps say so; 2, where a family has it: always first */
#ifndef CFG_SD
#define CFG_SD			0
#endif
/* boot from the eMMC's boot partition */
#ifndef CFG_EMMC
#define CFG_EMMC		0
#endif
/* U-Boot from the host whose USB download started this IPL */
#ifndef CFG_USB
#define CFG_USB			0
#endif
/* A/B copies chosen by the environment: writes flash */
#ifndef CFG_AB_SLOTS
#define CFG_AB_SLOTS		0
#endif
#ifndef CFG_UART_LOAD
#define CFG_UART_LOAD		1
#endif
/* uImage compression 9, raw deflate */
#ifndef CFG_INFLATE
#define CFG_INFLATE		0
#endif
/* RSA-2048/SHA-256 check when the header or a fuse asks for it */
#ifndef CFG_AUTH
#define CFG_AUTH		0
#endif
/* load the vendor's IPL_CUST in place of U-Boot */
#ifndef CFG_CHAIN_CUST
#define CFG_CHAIN_CUST		0
#endif
/* eFuse read and WRITE service at image offset 0x20 */
#ifndef CFG_EFUSE_SERVICE
#define CFG_EFUSE_SERVICE	0
#endif
/* context restore, SMC and CNTVOFF helpers nothing calls */
#ifndef CFG_MONITOR
#define CFG_MONITOR		0
#endif

#endif

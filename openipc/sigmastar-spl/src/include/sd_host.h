/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SD_HOST_H
#define SD_HOST_H

#include "sdmmc.h"

/* DMA buffers of the SD and eMMC code, where U-Boot's unpacker has its heap later */
#define SD_BUF		HEAP_ADDR

/* a whole eMMC boot partition stage */
#define MMC_BUF		0x22000000u

#define RSP_NONE	0
#define RSP_SHORT	0x02
#define RSP_LONG	0x03
#define RSP_BITS	0x03
#define RSP_BUSY	0x100
#define RSP_NO_CRC	0x200

/* FCIE_RST bits to wait for */
#define SD_RST_BUSY	0x0E
#define MMC_RST_BUSY	0x0C

void sd_host(uint16_t bank, uint16_t timing, unsigned int gen, uint8_t busy);
/* after sd_host(): the eMMC way to run jobs */
void sd_host_mmc(uint8_t func, uint16_t mode, uint16_t ctl);
void sd_clock(int on);
void sd_width(unsigned int bits);
void sd_reset(void);
/* with n blocks of size bytes to a DRAM address, or none */
int sd_job(uint8_t idx, uint32_t arg, uint16_t kind, uint32_t to, uint16_t size, uint16_t n);
uint32_t sd_answer(void);
void sd_steps(const struct sd_step *s);

#endif

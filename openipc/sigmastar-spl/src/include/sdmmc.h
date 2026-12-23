/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SDMMC_H
#define SDMMC_H

#include <stdint.h>

/* a list ends with reg 0 */
struct sd_step {
	uint32_t reg;
	uint16_t clr, set;
};

#define SD_MS		1u
#define SD_WAIT(ms)	{ SD_MS, 0, ms }

struct sd_slot {
	uint16_t bank, timing;
	/* the bit is low with a card in */
	uint32_t detect;
	uint16_t detect_bit;
	/* host: 1 has BOOT to clear, 2 also JOB_PATH, 3 also JOB_MODE */
	uint8_t gen;
	uint8_t off_ms, on_ms;
	const struct sd_step *setup, *off, *on, *slow, *fast;
};

struct mmc_slot {
	uint16_t bank;
	/* with a bit of the corner register set, timing_alt */
	uint16_t timing, timing_alt, alt_bit;
	uint8_t func, gen;
	uint16_t mode, ctl;
	/* the CMD0 sent before the reset, MMC_NO_IDLE for none */
	uint32_t idle;
	uint16_t sectors;
	const struct sd_step *setup, *clock, *reset;
	/* pads for a 4- and an 8-bit bus, 0 if the package has no such bus */
	const struct sd_step *pads[2];
};

#define MMC_NO_IDLE	1u

/* one of each per family: src/store/slot_<family>.c, or the family's own */
extern const struct sd_slot sd_slot;
extern const struct mmc_slot mmc_slot;

#define SECTOR_SHIFT	9
#define SECTOR		(1 << SECTOR_SHIFT)
#define SD_MAX_SECTORS	1024

int sd_init(void);
int sd_read(uint32_t at, void *to, uint32_t sectors);

/* the boot partition the ROM has started from; for a family with its own search */
int soc_bootpart_init(void);
int soc_bootpart_read(uint32_t from, uint32_t to, uint32_t len);

struct fat {
	int (*read)(uint32_t at, void *to, uint32_t sectors);
	/* two sectors that read() can fill */
	uint8_t *buf;
	uint32_t in_table, in_data;
	uint32_t table, table_sectors, root, root_sectors, data, last;
	uint32_t file, size, index, cluster;
	uint8_t bits, shift;
};

void fat_start(struct fat *f);
int fat_find(struct fat *f, const char *name);
int fat_read(struct fat *f, uint32_t from, void *to, uint32_t len);

#endif

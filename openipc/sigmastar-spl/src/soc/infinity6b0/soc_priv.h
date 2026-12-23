/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_PRIV_H
#define SOC_PRIV_H

#include <stdint.h>

/* which of the vendor's DRAM settings, see tables.c */
#ifndef CFG_DDR_SET
#define CFG_DDR_SET		0
#endif
/* memory self-test by the controller */
#ifndef CFG_BIST
#define CFG_BIST		1
#endif
/* return to a kernel suspended to RAM */
#ifndef CFG_RESUME
#define CFG_RESUME		0
#endif

/* with AUTH: IPL_CUST brings its key and the fuses have the key's hash, not the key */
#ifndef CFG_AUTH_KEY_HASH
#define CFG_AUTH_KEY_HASH	0
#endif

struct ddr_type {
	const char *name;
	uint32_t synth;
	uint16_t dig_01, dig_04, dig_05, dig_0a, dig_14;
	uint16_t timing[11];
	uint16_t dig2_40;
	uint16_t ana_02, ana_05, ana_07, ana_1e, ana_1f, ana_25, ana_26, ana_27;
	uint16_t ana_5c, ana_2a, drive;
	uint8_t ddr2, start;
	/* core voltage the DRAM speed needs */
	uint8_t level;
};

/* which lines set the core voltage */
enum { PADS_SAR, PADS_PM };

struct ddr_board {
	uint8_t bond, mode, pads;
	const struct ddr_type *type;
	uint16_t dig_02, dig_03, dig_06, dig_07, dig_08;
	uint16_t ana_1d, ana_28, ana_29;
	uint16_t rd_phase[2];
	uint16_t rd_lane, rd_bit[4];
	uint8_t wr_bit;
};

/* one register write: 16 bits, the low byte, the high byte, both one by one */
enum { WORD, LOW, HIGH, BYTES };

struct setting {
	uint16_t bank;
	uint8_t reg, how;
	uint16_t v;
};

extern const struct ddr_board boards[];
extern const uint8_t board_count;
extern const struct setting arbiter[];
extern const uint8_t arbiter_count;

const struct ddr_board *board_find(unsigned int bond);

void settings_write(const struct setting *s, unsigned int count);
#define SETTINGS(s)	settings_write(s, ARRAY_SIZE(s))

/* core voltage lines: 4 is the usual level, 3 the higher one */
void soc_voltage(const struct ddr_board *b, unsigned int level);
void soc_pads_init(void);
void soc_cpu_clock_init(void);
void soc_console_start(unsigned int bond, const struct ddr_board *b);
void soc_analog_init(void);
void soc_usb_stop(void);
void soc_flash_clock(void);
void soc_analog_trim(void);
void soc_disabled_check(void);
uint32_t soc_dram_start(unsigned int bond);

int resume_wanted(void);
void __attribute__((noreturn)) resume(void);

void ddr_init(const struct ddr_board *b);
void ddr_efuse_trim(void);
void miupll_init(uint32_t synth);
void ddr_open(void);
uint32_t ddr_size(void);
int ddr_bist(uint32_t size);

int auth_key_fused(uint32_t key);

#endif

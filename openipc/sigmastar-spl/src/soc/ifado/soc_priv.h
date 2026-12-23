/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_PRIV_H
#define SOC_PRIV_H

#include <stdint.h>

/* 0 is the newest vendor values, 1 the ones of the older loader */
#ifndef CFG_DDR_SET
#define CFG_DDR_SET	0
#endif
/* audio codec bits some vendor loaders set */
#ifndef CFG_AUDIO_INIT
#define CFG_AUDIO_INIT	0
#endif
/* leave the PM watchdog running, in seconds */
#ifndef CFG_WATCHDOG
#define CFG_WATCHDOG	0
#endif
/* pad and register list the board maker appended to the image */
#ifndef CFG_GPIO_TABLE
#define CFG_GPIO_TABLE	0
#endif

#define DDR_SET(first, second)	(CFG_DDR_SET ? (second) : (first))

struct ddr_type;

uint16_t efuse(unsigned int reg, unsigned int hi, unsigned int lo);
int efuse_bit(unsigned int reg, unsigned int bit);

void soc_publish_part(void);
void soc_reset_cause(void);
void soc_clocks_init(void);
void soc_flash_clocks(void);
void soc_disabled_check(void);
void soc_region_check(void);
void soc_analog_trim(void);
void soc_gpio_table(void);
void soc_audio_init(void);
void soc_watchdog(void);

const struct ddr_type *ddr_init(unsigned int bond);
void ddr_trim(void);
void ddr_misc(void);
void miupll_init(void);
uint32_t ddr_size(unsigned int bond);
int ddr_bist(uint32_t size);
void dram_restart(void);
void ddr_arbiter(void);
int is_ddr3(void);

uint32_t handoff_install(uint32_t entry);

#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_PRIV_H
#define SOC_PRIV_H

#include <stdint.h>

enum line { LINE_SDK = 1, LINE_XM, LINE_NVR };
enum ddr { DDR2_64M, DDR3_128M, DDR3_256M };

struct board {
	uint8_t bond, line, ddr;
	uint16_t pll;
};

const struct board *board_find(unsigned int bond);

uint32_t fuse(unsigned int word);
int fuse_wide(void);

void soc_pads_init(const struct board *b);
void soc_clocks_init(void);
void soc_reset_cause(const struct board *b);
void soc_usb_init(void);
void soc_cpu_clock_init(void);
void soc_clocks_switch(const struct board *b);
void soc_disabled_check(const struct board *b);
void soc_disabled_off(const struct board *b);
void soc_analog_trim(void);
void soc_publish_package(unsigned int bond);

void ddr_init(const struct board *b);
void ddr_trim(void);
void ddr_bandwidth(void);
void ddr_open(void);
uint32_t ddr_size(void);
void ddr_bist_reset(void);
int ddr_bist(uint32_t size);

#endif

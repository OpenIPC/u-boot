/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_PRIV_H
#define SOC_PRIV_H

#include <stdint.h>
#include "load.h"

/* vendor revision followed: 0 g85ea583, 1 g3a6f3e9, 2 gb434581, 3 g7ea8b71 */
#ifndef CFG_HW_REV
#define CFG_HW_REV		3
#endif
/* the DDR3 of packages 10 and 11: 1866, 2133 or 1200 Mb/s, x4 or x8 set */
#ifndef CFG_DDR_RATE
#define CFG_DDR_RATE		1866
#endif
#ifndef CFG_DDR_X8
#define CFG_DDR_X8		0
#endif
/* external DDR3 of package 37: 0 four-layer board, 1 six-layer, 2 the older values */
#ifndef CFG_DDR_BOARD
#define CFG_DDR_BOARD		0
#endif
/* 1.5% spread spectrum on the DRAM clock */
#ifndef CFG_DDR_SPREAD
#define CFG_DDR_SPREAD		0
#endif
/* MIU clock 468 MHz on every package */
#ifndef CFG_MIU_468
#define CFG_MIU_468		0
#endif
/* CPU JTAG on its pads */
#ifndef CFG_CPU_JTAG
#define CFG_CPU_JTAG		1
#endif
/* trims for a board without RTC power */
#ifndef CFG_PM_TRIM
#define CFG_PM_TRIM		0
#endif
/* 1: shorter waits, no BIST; 2: also the fastboot images' clock switch, no size register */
#ifndef CFG_FAST_INIT
#define CFG_FAST_INIT		0
#endif
#ifndef CFG_USB_RESUME
#define CFG_USB_RESUME		0
#endif
/* DRAM kept in self-refresh over a suspend */
#ifndef CFG_RESUME
#define CFG_RESUME		0
#endif
/* set the flash up for four-wire reads, may write its status register */
#ifndef CFG_NOR_QUAD
#define CFG_NOR_QUAD		0
#endif


_Static_assert(CFG_DDR_RATE == 1866 || CFG_DDR_RATE == 2133 || CFG_DDR_RATE == 1200,
	       "DDR_RATE is 1866, 2133 or 1200");

#define PACKAGE_MCP	0x37
#define PACKAGE_SMALL	0x80

unsigned int package(void);
uint16_t fuse(unsigned int reg);
unsigned int fuse_off(void);
int fuse_wide(void);

void soc_pads_init(void);
void soc_clocks_init(void);
void soc_disabled_check(void);
void soc_disabled_off(void);
void soc_reset_cause(void);
void soc_bus_init(void);
void soc_clocks_switch(void);
void soc_publish_package(unsigned int bond);
void soc_rtc_trim(void);
void soc_analog_trim(void);

int ddr_init(unsigned int bond);
void ddr_trim(void);
void miupll_init(unsigned int bond);
void ddr_open(unsigned int bond);
uint32_t ddr_size(void);
int ddr_bist(uint32_t size);

void resume_check(void);

#endif

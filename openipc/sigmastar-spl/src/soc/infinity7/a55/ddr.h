/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef DDR_H
#define DDR_H

#include "ipl.h"
#include "regs.h"

/* streams of a register offset and values for the PHY's three banks, ended by 0 */
#define AT(reg, n)	((n) << 9 | (reg))
/* the values of channel 0 or a cold boot, then those of channel 1 or a resume */
#define PAIRS(reg, n)	(0x8000 | AT(reg, n))
#define WAIT_MS(n)	(n)
/* the same for the memory controller, by byte offset */
#define AT32(off, n)	((uint32_t)(n) << 12 | (off))
#define PAIRS32(off, n)	(0x80000000u | AT32(off, n))

struct ddr_chan {
	uint16_t phy, ctl;
	uint32_t mc;
};

struct mr {
	uint16_t v;
	uint8_t start, end, wait;
};

struct ddr_set {
	const char *name;
	const uint16_t *pll[2], *pll_on;
	uint8_t lpddr4, releases, mrs;
	const uint32_t *ddrc;
	const uint16_t *lanes, *pads, *start, *finish;
	const struct mr *mr;
};

extern const struct ddr_set ddr_set;
extern const uint16_t ddr_dll[];

void ddr_emit(const struct ddr_chan *c, const uint16_t *t, int alt);
void ddr_channel(const struct ddr_chan *c, int alt);
void ddr_start(const struct ddr_chan *c, unsigned int n);

#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "a55.h"

static uint32_t fuse(uint32_t fuses, unsigned int at, unsigned int width)
{
	uint32_t a = fuses + (at >> 4 << 2);
	uint32_t v = r16(a) >> (at & 15);

	if ((at & 15) + width > 16)
		v |= (uint32_t)r16(a + 4) << (16 - (at & 15));
	return v & ((1u << width) - 1);
}

void trims_apply(uint32_t fuses, const struct trim *t, unsigned int n)
{
	uint16_t v;

	for (; n--; t++) {
		v = t->dflt;
		if (t->width && fuse(fuses, t->valid, 1))
			v = fuse(fuses, t->field, t->width);
		else if (v == KEEP)
			continue;
		rmw16(REG(t->bank, t->reg), t->clr, v << t->shift);
	}
}

int drive_delta(unsigned int code)
{
	return code > 3 ? (int)code - 4 : -(int)code;
}

uint16_t nudge(unsigned int v, int delta, unsigned int max)
{
	int n = (int)v + delta;

	return n < 1 ? 1 : n > (int)max ? (int)max : n;
}

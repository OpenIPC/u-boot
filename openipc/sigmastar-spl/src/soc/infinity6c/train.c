/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define BIST_CTRL	REG(MIU_DIG, 0x70)
#define BIST_START	0x0001
#define BIST_SWEEP	0x0080
#define BIST_FAIL	0x6000
#define BIST_DONE	0x8000

#define DQ_BITS		16
#define WR_STEPS	14
#define RD_MAX_PHASE	0x7F

uint32_t ddr_size(void)
{
	static const struct {
		uint32_t offset, tag, size;
		uint8_t code;
	} probe[] = {
#if CFG_HW_REV
		{ 0x00000000, 0x11111111, 0x40000000, 10 },
#else
		{ 0x00000000, 0x11111111, 0x20000000, 9 },
#endif
		{ 0x02000000, 0x33333333, 0x04000000, 6 },
		{ 0x04000000, 0x22222222, 0x08000000, 7 },
		{ 0x08000000, 0x44444444, 0x10000000, 8 },
#if CFG_HW_REV
		{ 0x10000000, 0x88888888, 0x20000000, 9 },
		{ 0x20000000, 0x66666666, 0x02000000, 5 },
#else
		{ 0x10000000, 0x88888888, 0x02000000, 5 },
#endif
	};
	const unsigned int last = ARRAY_SIZE(probe) - 1;
	unsigned int i;

	for (i = 0; i <= last; i++)
		*(volatile uint32_t *)(DRAM_BASE + probe[i].offset) = probe[i].tag;
	for (i = 0; i <= last; i++) {
		unsigned int n = !i || i == last ? i : last - i;
		uint32_t at = n == last ? 0 : probe[n].offset;

		if (*(volatile uint32_t *)(DRAM_BASE + at) != probe[n].tag)
			continue;
		rmw16(REG(0x1659, 0x0D), 0xF, probe[n].code);
		return probe[n].size;
	}
	return 0;
}

static void bist_setup(uint32_t last, uint16_t pattern)
{
	w16(REG(MIU_DIG, 0x71), 0);
	w16(REG(MIU_DIG, 0x72), last);
	w16(REG(MIU_DIG, 0x73), last >> 16);
	w16(REG(MIU_DIG, 0x74), pattern);
}

int ddr_bist(uint32_t size)
{
	uint16_t v;

	w16(BIST_CTRL, 0);
	bist_setup((size - 0x100000 - 1) >> 4, 0x5AA5);
	w16(REG(MIU_DIG, 0x78), 0);
	w16(BIST_CTRL, BIST_START);
	do {
		v = r16(BIST_CTRL);
	} while (!(v & BIST_DONE));
	if (v & BIST_FAIL)
		return -1;
	w16(REG(MIU_DIG, 0x78), 0);
	w16(BIST_CTRL, 0);
	return 0;
}

static void bist_view(void)
{
	w16(REG(MIU_ANA2, 0x66), 0x3210);
	w16(REG(MIU_ANA2, 0x67), 0x16);
}

static uint16_t bist_sweep(int read_view)
{
	uint16_t bad = 0;
	unsigned int i;

	w16(REG(MIU_DIG, 0x73), 1);
	for (i = 0; i < 6; i++) {
		w16(BIST_CTRL, BIST_SWEEP | i << 1);
		if (read_view && !i)
			bist_view();
		w16(BIST_CTRL, BIST_SWEEP | i << 1 | BIST_START);
		delay_ticks(TICKS_1MS);
		bad |= r16(REG(MIU_DIG, 0x77));
	}
	return bad;
}

static unsigned int window_sum(const uint16_t *bad, unsigned int steps,
			       unsigned int bit)
{
	unsigned int lo = 0, hi;

	while (lo < steps) {
		if (bad[lo] >> bit & 1) {
			lo++;
			continue;
		}
		for (hi = lo; hi + 1 < steps && !(bad[hi + 1] >> bit & 1); hi++)
			;
		if (hi > lo + 1)
			return lo + hi;
		lo = hi + 1;
	}
	return 0;
}

static unsigned int nibble(int v)
{
	return v < 0 ? 0 : v > 15 ? 15 : v;
}

uint32_t ddr_train_read(void)
{
	uint16_t bad[RD_MAX_PHASE + 1];
	unsigned int sum[DQ_BITS], late[2] = { 0, 0 };
	unsigned int last, phase, bit, lane;
	uint32_t failed = 0;

	w16(REG(MIU_ANA, 0x38), 0);
	w16(REG(MIU_ANA, 0x48), 0xF0F0);
	w16(REG(MIU_ANA, 0x4A), 0);
	w16(REG(MIU_ANA, 0x4B), 0);
	for (bit = 0; bit < 8; bit++)
		w16(REG(MIU_ANA, 0x50 + bit), 0);
	w16(BIST_CTRL, 0x90);
	bist_setup(0x10000, 0xA55A);

	last = r16(REG(MIU_ANA, 0x33));
	if (last > RD_MAX_PHASE)
		last = RD_MAX_PHASE;
	for (phase = 0; phase <= last; phase++) {
		w16(REG(MIU_ANA, 0x38), 0);
		w16(REG(MIU_ANA, 0x36), phase | phase << 8);
		w16(REG(MIU_ANA, 0x37), phase | phase << 8);
		w16(REG(MIU_ANA, 0x38), 0x0800);
		bad[phase] = bist_sweep(1);
	}
	w16(BIST_CTRL, 0);

	for (bit = 0; bit < DQ_BITS; bit++) {
		sum[bit] = window_sum(bad, last + 1, bit);
		if (!sum[bit])
			failed |= 1u << bit;
		if (sum[bit] > late[bit >> 3])
			late[bit >> 3] = sum[bit];
	}

	w16(REG(MIU_ANA, 0x38), 0);
	for (lane = 0; lane < 2; lane++) {
		int skew = late[lane] - last;
		unsigned int shift = lane << 3;

		if (skew < 0) {
			rmw16(REG(MIU_ANA, 0x4A), 0, 0x10 << shift);
			skew = -skew;
		}
		rmw16(REG(MIU_ANA, 0x4A), 0, (skew >> 1 & 0xF) << shift);
	}
	for (bit = 0; bit < DQ_BITS; bit++) {
		unsigned int skew = (late[bit >> 3] - sum[bit]) >> 1;

		if (skew > 15)
			failed |= 1u << bit;
		rmw16(REG(MIU_ANA, 0x50 + (bit >> 2)), 0,
		      nibble(skew) << ((bit & 3) << 2));
	}
	w16(REG(MIU_ANA, 0x38), 0x0800);
	w16(REG(MIU_ANA2, 0x67), 0x16);
	w16(REG(MIU_ANA, 0x48), 0xF0F1);
	return failed;
}

static unsigned int wr_coarse(unsigned int step)
{
	return step < 6 ? 0 : (step - 4) >> 1;
}

static void wr_fine(unsigned int first, uint16_t fine)
{
	unsigned int i;

	for (i = 0; i < 4; i++)
		w16(REG(MIU_ANA, first + i), fine * 0x1111);
	w16(REG(MIU_ANA, first + 4), fine * 0x11);
}

uint32_t ddr_train_write(void)
{
	uint16_t bad[WR_STEPS];
	unsigned int centre[DQ_BITS], avg[2];
	unsigned int step, bit, lane, coarse = 0;
	uint32_t failed = 0, spread = 0;

	w16(BIST_CTRL, BIST_SWEEP);
	bist_view();
	bist_setup(0x10000, 0xA55A);
	for (step = 0; step < WR_STEPS; step++) {
		unsigned int c = wr_coarse(step);

		w16(REG(MIU_ANA, 0x17), c * 0x1111);
		wr_fine(0x68, step - 2 * c);
		wr_fine(0x70, step - 2 * c);
		bad[step] = bist_sweep(0);
	}
	w16(BIST_CTRL, 0);

	for (lane = 0; lane < 2; lane++) {
		unsigned int early = ~0u, late = 0, sum = 0;

		for (bit = lane << 3; bit < (lane + 1) << 3; bit++) {
			unsigned int c = window_sum(bad, WR_STEPS, bit) >> 1;

			centre[bit] = c;
			sum += c;
			if (!c)
				failed |= 1u << bit;
			if (c < early)
				early = c;
			if (c > late)
				late = c;
		}
		avg[lane] = sum >> 3;
		if (early < 2 * wr_coarse(late))
			spread |= 0xFFu << (lane << 3);
		if (wr_coarse(late) > coarse)
			coarse = wr_coarse(late);
	}
	if (spread)
		return failed | spread;

	w16(REG(MIU_ANA, 0x17), coarse * 0x1111);
	for (bit = 0; bit < DQ_BITS; bit += 4) {
		uint16_t v = 0;
		unsigned int i;

		for (i = 0; i < 4; i++)
			v |= nibble(centre[bit + i] - 2 * coarse) << (i << 2);
		w16(REG(MIU_ANA, 0x68 + (bit >> 2)), v);
	}
	w16(REG(MIU_ANA, 0x6C), nibble(avg[0] - 2 * coarse) |
				nibble(avg[1] - 2 * coarse) << 4);
	return failed;
}

void ddr_finish(void)
{
	rmw16(REG(MIU_DIG, 0x7F), 0, 0x0800);
}

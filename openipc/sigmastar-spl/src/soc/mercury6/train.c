/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define BIST_CTRL	DIG(0x70)
#define BIST_START	0x0001
#define BIST_SWEEP	0x0080
#define BIST_FAIL	0x6000
#define BIST_DONE	0x8000
#define BIST_VIEW	DIG(0x73)
#define VIEW_LOW	0xC001
#define VIEW_HIGH	0x3001

#define DQ_BITS		32
#define LANES		4
#define WR_STEPS	14
#define RD_MAX_PHASE	0x7F
#define BUS_32		0x0004

#define REMAP_CTRL	REG(MIU_DIG2, 0x50)
#define REMAP_TRY	0x35000000u

/* where the registers keep a DRAM byte lane's settings */
static const struct {
	uint8_t rd_lane, rd_shift, rd_bits, wr_bits, wr_dqm;
} lanes[LANES] = {
	{ 0x4A, 0, 0x50, 0x68, 0x6C },
	{ 0x4B, 0, 0x54, 0x70, 0x74 },
	{ 0x4B, 8, 0x52, 0x72, 0x74 },
	{ 0x4A, 8, 0x56, 0x6A, 0x6C },
};

static const uint8_t lane_order[LANES] = { 0, 3, 1, 2 };

static void size_latch(void)
{
	rmw16(DIG(0x6F), 0, 1);
	rmw16(DIG(0x6F), 1, 0);
}

#if CFG_DDR_2G
static int ddr_has_2g(void)
{
	volatile uint32_t *base = (volatile uint32_t *)DRAM_BASE;
	volatile uint32_t *far = (volatile uint32_t *)REMAP_TRY;
	unsigned int i;
	int found = 0;

	*base = 0x12345678;
	*far = 0x9ABCDEF0;
	w16(REMAP_CTRL, 0);
	rmw16(REMAP_CTRL, 0, 0x30);
	while (!(r16(REMAP_CTRL) & 0x40))
		;
	w16(REMAP_CTRL, 0);
	rmw16(REMAP_CTRL, 6, 4);
	rmw16(REMAP_CTRL, 0xFF80, 0x2000);
	for (i = 0; i < 1024; i++) {
		w16(REG(MIU_DIG2, 0x52), i);
		w16(REG(MIU_DIG2, 0x51), i | 0x8000);
		rmw16(REG(MIU_DIG2, 0x5B), 0, 1);
	}
	rmw16(REMAP_CTRL, 0, 1);
	rmw16(REG(MIU_DIG2, 0x59), 0x2A, 0);
	if (*far != 0x12345678 && *far != 0x9ABCDEF0) {
		*base = 0x11223344;
		*far = 0x33445566;
		found = *base == 0x11223344 && *far == 0x33445566;
	}
	if (found) {
		rmw16(DIG(0x69), 0xF000, 0xB000);
		size_latch();
	}
	rmw16(REMAP_CTRL, 1, 0);
	rmw16(REG(MIU_DIG2, 0x59), 0, 0x2A);
	return found;
}
#endif

static uint32_t size_look(void)
{
	static const struct {
		uint32_t offset, tag, size;
		uint8_t code;
	} probe[] = {
		{ 0x00000000, 0x11111111, 0x40000000, 10 },
		{ 0x02000000, 0x33333333, 0x04000000, 6 },
		{ 0x04000000, 0x22222222, 0x08000000, 7 },
		{ 0x08000000, 0x44444444, 0x10000000, 8 },
		{ 0x10000000, 0x88888888, 0x20000000, 9 },
		{ 0x20000000, 0x99999999, 0x02000000, 5 },
	};
	const unsigned int last = ARRAY_SIZE(probe) - 1;
	unsigned int i;

#if CFG_DDR_2G
	if (ddr_has_2g())
		return 0x80000000u;
#endif
	for (i = 0; i <= last; i++)
		*(volatile uint32_t *)(DRAM_BASE + probe[i].offset) = probe[i].tag;
	for (i = 0; i <= last; i++) {
		unsigned int n = !i || i == last ? i : last - i;
		uint32_t at = n == last ? 0 : probe[n].offset;

		if (*(volatile uint32_t *)(DRAM_BASE + at) != probe[n].tag)
			continue;
		rmw16(DIG(0x69), 0xF000, probe[n].code << 12);
		size_latch();
		return probe[n].size;
	}
	return 0;
}

uint32_t ddr_size(unsigned int bond)
{
	uint32_t size = size_look();

	if (!size && bond == BOND_EXTERNAL && r16(DIG(0x01)) & BUS_32) {
		print("one DRAM chip\r\n");
		rmw16(DIG(0x01), BUS_32, 0);
		rmw16(DIG(0x6B), 0, 1);
		delay_ticks(TICKS_250US);
		size = size_look();
	}
	if (!size)
		size_latch();
	return size;
}

int ddr_bist(uint32_t size)
{
	uint32_t last = (size - 0x100000 - 1) >> 4;
	uint16_t v;

	w16(BIST_CTRL, 0);
	w16(DIG(0x71), 0);
	w16(DIG(0x72), last);
	w16(DIG(0x73), last >> 16);
	w16(DIG(0x74), 0x5AA5);
	w16(DIG(0x78), 0);
	w16(BIST_CTRL, BIST_START);
	do {
		v = r16(BIST_CTRL);
	} while (!(v & BIST_DONE));
	if (v & BIST_FAIL)
		return -1;
	w16(DIG(0x78), 0);
	w16(BIST_CTRL, 0);
	return 0;
}

static void sweep_setup(uint16_t ctrl)
{
	w16(BIST_CTRL, ctrl);
	if (ctrl == BIST_SWEEP) {
		w16(REG(MIU_ANA2, 0x66), 0x3210);
		w16(REG(MIU_ANA2, 0x67), 0x16);
	}
	w16(DIG(0x71), 0);
	w16(DIG(0x72), 0);
	w16(BIST_VIEW, 1);
	w16(DIG(0x74), 0xA55A);
}

static uint16_t sweep_half(uint16_t view, int rd)
{
	uint16_t bad = 0;
	unsigned int i;

	w16(BIST_VIEW, view);
	for (i = 0; i < 6; i++) {
		w16(BIST_CTRL, BIST_SWEEP | i << 1);
		if (rd && !i) {
			w16(REG(MIU_ANA2, 0x66), 0x3210);
			w16(REG(MIU_ANA2, 0x67), 0x16);
		}
		w16(BIST_CTRL, BIST_SWEEP | i << 1 | BIST_START);
		delay_ticks(TICKS_1MS);
		bad |= r16(DIG(0x77));
	}
	return bad;
}

static uint32_t sweep(int rd)
{
	uint32_t bad = sweep_half(VIEW_LOW, rd);

	return bad | (uint32_t)sweep_half(VIEW_HIGH, rd) << 16;
}

static unsigned int window_sum(const uint32_t *bad, unsigned int steps,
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

static uint32_t wired(uint32_t failed)
{
	return r16(DIG(0x01)) & BUS_32 ? failed : failed & 0xFFFF;
}

uint32_t ddr_train_read(void)
{
	uint32_t bad[RD_MAX_PHASE + 1], failed = 0;
	unsigned int sum[DQ_BITS], late[LANES] = { 0 };
	unsigned int last, phase, bit, i;

	w16(ANA(0x38), 0);
	w16(ANA(0x48), 0xF0F0);
	w16(ANA(0x4A), 0);
	w16(ANA(0x4B), 0);
	for (i = 0x50; i < 0x58; i++)
		w16(ANA(i), 0);
	sweep_setup(0x90);

	last = r16(ANA(0x33));
	if (last > RD_MAX_PHASE)
		last = RD_MAX_PHASE;
	for (phase = 0; phase <= last; phase++) {
		w16(ANA(0x38), 0);
		w16(ANA(0x36), phase | phase << 8);
		w16(ANA(0x37), phase | phase << 8);
		w16(ANA(0x38), 0x0800);
		bad[phase] = sweep(1);
	}
	w16(BIST_CTRL, 0);

	for (bit = 0; bit < DQ_BITS; bit++) {
		sum[bit] = window_sum(bad, last + 1, bit);
		if (!sum[bit])
			failed |= 1u << bit;
		if (sum[bit] > late[bit >> 3])
			late[bit >> 3] = sum[bit];
	}

	w16(ANA(0x38), 0);
	for (i = 0; i < LANES; i++) {
		uint32_t reg = ANA(lanes[i].rd_lane);
		int skew = late[i] - last;

		if (skew < 0) {
			rmw16(reg, 0, 0x10 << lanes[i].rd_shift);
			skew = -skew;
		}
		rmw16(reg, 0, (skew >> 1 & 0xF) << lanes[i].rd_shift);
	}
	for (i = 0; i < DQ_BITS; i++) {
		unsigned int lane = lane_order[i >> 3], skew;

		bit = lane << 3 | (i & 7);
		skew = (late[lane] - sum[bit]) >> 1;
		if (skew > 15)
			failed |= 1u << bit;
		rmw16(ANA(lanes[lane].rd_bits + (i >> 2 & 1)), 0,
		      nibble(skew) << ((i & 3) << 2));
	}
	w16(ANA(0x38), 0x0800);
	w16(ANA(0x48), 0xF0F1);
	w16(REG(MIU_ANA2, 0x67), 0x16);
	return wired(failed);
}

static unsigned int wr_coarse(unsigned int step)
{
	return step < 6 ? 0 : (step - 4) >> 1;
}

static void wr_fine(unsigned int first, uint16_t fine)
{
	unsigned int i;

	for (i = 0; i < 4; i++)
		w16(ANA(first + i), fine * 0x1111);
	w16(ANA(first + 4), fine * 0x11);
}

static void wr_table(uint16_t *v, int restore)
{
	static const uint8_t regs[] = {
		0x17, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x70, 0x71, 0x72, 0x73, 0x74,
	};
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(regs); i++) {
		if (restore)
			w16(ANA(regs[i]), v[i]);
		else
			v[i] = r16(ANA(regs[i]));
	}
}

uint32_t ddr_train_write(void)
{
	uint32_t bad[WR_STEPS], failed = 0, spread = 0;
	uint16_t table[11];
	unsigned int centre[DQ_BITS], avg[LANES], coarse[LANES];
	unsigned int step, bit, i, a, b;

	wr_table(table, 0);
	sweep_setup(BIST_SWEEP);
	for (step = 0; step < WR_STEPS; step++) {
		unsigned int c = wr_coarse(step);

		w16(ANA(0x17), c * 0x1111);
		wr_fine(0x68, step - 2 * c);
		wr_fine(0x70, step - 2 * c);
		bad[step] = sweep(0);
	}
	w16(BIST_CTRL, 0);

	for (i = 0; i < LANES; i++) {
		unsigned int early = ~0u, late = 0, sum = 0;

		for (bit = i << 3; bit < (i + 1) << 3; bit++) {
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
		avg[i] = sum >> 3;
		coarse[i] = wr_coarse(late);
		if (coarse[i] && early + 5 < late)
			spread |= 0xFFu << (i << 3);
	}
	if (spread) {
		wr_table(table, 1);
		return wired(failed | spread);
	}

	a = coarse[0] > coarse[1] ? coarse[0] : coarse[1];
	b = coarse[2] > coarse[3] ? coarse[2] : coarse[3];
	coarse[0] = coarse[1] = a;
	coarse[2] = coarse[3] = b;
	w16(ANA(0x17), a * 0x0101 | b * 0x1010);
	for (i = 0; i < LANES; i++) {
		unsigned int lane = lane_order[i], n;

		for (n = 0; n < 8; n += 4) {
			uint16_t v = 0;

			for (bit = 0; bit < 4; bit++)
				v |= nibble(centre[lane << 3 | n | bit] - 2 * coarse[lane])
				     << (bit << 2);
			w16(ANA(lanes[lane].wr_bits + (n >> 2)), v);
		}
		if (i & 1)
			w16(ANA(lanes[lane].wr_dqm),
			    nibble(avg[lane_order[i - 1]] - 2 * coarse[lane_order[i - 1]]) |
			    nibble(avg[lane] - 2 * coarse[lane]) << 4);
	}
	return wired(failed);
}

void ddr_finish(void)
{
	rmw16(DIG(0x7F), 0, 0x0800);
}

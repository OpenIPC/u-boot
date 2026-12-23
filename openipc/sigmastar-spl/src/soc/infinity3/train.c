/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define CAL_CTRL	REG(MIU_ANA2, 0x3C)
#define CAL_DONE	0x8000
#define CAL_KEY		(DDR_SET_OLD ? 0x11C0 : 0x00C0)

#define BIST_CTRL	REG(MIU_DIG, 0x70)
#define BIST_START	0x0001
#define BIST_FAIL	0x6000
#define BIST_DONE	0x8000
#define BIST_SPARE	(CFG_DDR_SET ? 0 : 0x100000)

static void ana(unsigned int n, uint16_t v)
{
	w16(REG(MIU_ANA, n), v);
}

static void phases_clear(void)
{
	unsigned int i;

	for (i = 0; i < 3; i++)
		ana(0x20 + i, 0);
}

static unsigned int skew(unsigned int measured, unsigned int half)
{
	unsigned int late = measured > half;
	unsigned int v = late ? measured - half : half - measured;

	return (v < 15 ? v : 15) | (late ? 0 : 0x10);
}

void ddr_read_calibrate(void)
{
	unsigned int lane, dqs[2], half;

	w16(REG(MIU_ANA2, 0x0E), 0x8000);
	w16(CAL_CTRL, 0x0004);
	w16(CAL_CTRL, 0);
	w16(REG(MIU_ANA2, 0x38), 0);
	w16(REG(MIU_ANA2, 0x39), 0);
	w16(REG(MIU_ANA2, 0x3A), 0x0C61);
	w16(REG(MIU_DIG, 0x72), 0x2400);
	w16(REG(MIU_DIG, 0x73), 0);
	for (lane = 0; lane < 2; lane++) {
		w16(REG(MIU_DIG, 0x6A), CAL_KEY);
		w16(REG(MIU_DIG, 0x6A), CAL_KEY | 1);
	}
	w16(REG(MIU_ANA2, 0x39), 0x2000);
	ana(0x38, 0);
	w16(CAL_CTRL, 0);
	w16(CAL_CTRL, 0x0004);
	w16(CAL_CTRL, 0);
	ana(0x48, 0x00F0);
	phases_clear();
	ana(0x38, 0x0800);
	w16(REG(MIU_ANA2, 0x3B), 1);
	w16(CAL_CTRL, 0x0013);
	delay_ticks(10 * TICKS_1MS);
	if (wait_bit(CAL_CTRL, CAL_DONE, 100 * TICKS_1MS))
		halt("no answer from the external DRAM");

	for (lane = 0; lane < 2; lane++) {
		uint16_t lo, hi;

		ana(0x60, lane);
		lo = r16(REG(MIU_ANA, 0x61));
		hi = r16(REG(MIU_ANA, 0x62));
		ana(0x50 + 2 * lane, lo);
		ana(0x51 + 2 * lane, hi);
		dqs[lane] = r16(REG(MIU_ANA, 0x63)) & 0x7F;
	}
	ana(0x30, 0x33C8);
	half = (r16(REG(MIU_ANA, 0x33)) & 0x7F) >> 1;
	ana(0x4A, skew(dqs[0], half) | skew(dqs[1], half) << 8);
	ana(0x38, 0);
	phases_clear();
	ana(0x48, 0xF0F1);
	w16(CAL_CTRL, 0);
	w16(REG(MIU_ANA2, 0x3A), 0x0C60);
	ana(0x38, 0x0800);
	w16(REG(MIU_ANA2, 0x0E), 0);
	delay_ticks(5 * TICKS_1US);
	rmw16(REG(MIU_DIG, 0x6A), 1, 0);
}

uint32_t ddr_size(void)
{
	static const struct {
		uint32_t offset, tag, size;
		uint8_t code;
	} probe[] = {
		{ 0x00000000, 0x11111111, 0x20000000, 9 },
		{ 0x02000000, 0x33333333, 0x04000000, 6 },
		{ 0x04000000, 0x22222222, 0x08000000, 7 },
		{ 0x08000000, 0x44444444, 0x10000000, 8 },
		{ 0x10000000, 0x88888888, 0x02000000, 5 },
	};
	static const uint8_t order[] = { 0, 3, 2, 1, 4 };
	unsigned int i;

	for (i = 0; i < 5; i++)
		*(volatile uint32_t *)(DRAM_BASE + probe[i].offset) = probe[i].tag;
	for (i = 0; i < 5; i++) {
		unsigned int n = order[i];
		uint32_t at = n == 4 ? 0 : probe[n].offset;

		if (*(volatile uint32_t *)(DRAM_BASE + at) != probe[n].tag)
			continue;
		rmw16(REG(MIU_DIG, 0x69), 0xF000, probe[n].code << 12);
		if (!DDR_SET_OLD) {
			rmw16(REG(MIU_DIG, 0x6F), 0, 1);
			rmw16(REG(MIU_DIG, 0x6F), 1, 0);
		}
		return probe[n].size;
	}
	return 0;
}

int ddr_bist(uint32_t size)
{
	uint32_t last = (size - BIST_SPARE - 1) >> 4;
	uint16_t v;

	w16(BIST_CTRL, 0);
	w16(REG(MIU_DIG, 0x71), 0);
	w16(REG(MIU_DIG, 0x72), last);
	w16(REG(MIU_DIG, 0x73), last >> 16);
	w16(REG(MIU_DIG, 0x74), 0x5AA5);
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

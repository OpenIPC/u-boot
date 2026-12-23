/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define ALL		7

#define ANA(n)		REG(MIU_ANA, n)
#define ANA2(n)		REG(MIU_ANA2, n)
#define DIG(n)		REG(MIU_DIG, n)
#define DRIVE_MSB	ANA(0x6F)

struct ddr_type {
	uint32_t synth, power, settle, last[2];
	uint16_t clock, mode, reset;
};

static const struct ddr_type types[] = {
	[DDR2_64M] = { 0x298000, 12000, 12000, { 12000, 12000 }, 0x4000, 1, 0x0F },
	[DDR3_128M] = { 0x1E8F5C, 12000, 12000, { 12000, 12000 }, 0xC000, 2, 0x0F },
	[DDR3_256M] = { 0x1E8F5C, 48000, 360000, { 120000, 120000 }, 0xC000, 2, 0x1F },
};

/* timing, phases and drive, by type */
static const struct {
	uint16_t bank;
	uint8_t reg, types;
	uint16_t val[3];
} setup[] = {
	{ MIU_ANA, 0x11, ALL, { 0x0004, 0x0004, 0x0004 } },
	{ MIU_ANA, 0x16, ALL, { 0x0114, 0x0114, 0x0114 } },
	{ MIU_ANA, 0x44, ALL, { 0x0011, 0x0011, 0x0017 } },
	{ MIU_DIG, 0x01, ALL, { 0x0292, 0x02A3, 0x02A3 } },
	{ MIU_DIG, 0x02, ALL, { 0x0052, 0x0054, 0x0055 } },
	{ MIU_DIG, 0x03, ALL, { 0x1B50, 0x1570, 0x1670 } },
	{ MIU_DIG, 0x04, ALL, { 0x1E99, 0x20DD, 0x24EE } },
	{ MIU_DIG, 0x05, ALL, { 0x2777, 0x2D76, 0x3287 } },
	{ MIU_DIG, 0x06, ALL, { 0x95A8, 0xE7E9, 0xE80A } },
	{ MIU_DIG, 0x07, ALL, { 0x404C, 0x4096, 0xC096 } },
	{ MIU_DIG, 0x08, ALL, { 0x0203, 0x1F14, 0x1124 } },
	{ MIU_DIG, 0x09, ALL, { 0x4004, 0x4004, 0x4004 } },
	{ MIU_DIG, 0x0A, ALL, { 0x8000, 0x8020, 0x8028 } },
	{ MIU_DIG, 0x0B, ALL, { 0xC000, 0xC000, 0xC000 } },
	{ MIU_DIG, 0x14, ALL, { 0x0070, 0x00B0, 0x00C0 } },
	{ MIU_DIG, 0x69, 1 << DDR2_64M, { 0x6000, 0x0000, 0x0000 } },
	{ MIU_DIG2, 0x11, ALL, { 0x0003, 0x0003, 0x0003 } },
	{ MIU_DIG2, 0x1F, 1 << DDR2_64M, { 0x0000, 0x0000, 0x0000 } },
	{ MIU_DIG2, 0x20, ALL, { 0x0909, 0x0D0D, 0x0E0E } },
	{ MIU_DIG2, 0x21, ALL, { 0x071E, 0x0620, 0x0724 } },
	{ MIU_DIG2, 0x22, ALL, { 0x2707, 0x2D07, 0x3208 } },
	{ MIU_DIG2, 0x23, ALL, { 0x0908, 0x0E09, 0x100A } },
	{ MIU_DIG2, 0x24, ALL, { 0x0905, 0x0E07, 0x0E08 } },
	{ MIU_DIG2, 0x25, ALL, { 0x0304, 0x0504, 0x0604 } },
	{ MIU_DIG2, 0x26, ALL, { 0x0528, 0x0528, 0x052A } },
	{ MIU_DIG2, 0x27, ALL, { 0x0046, 0x0096, 0x00AB } },
	{ MIU_DIG2, 0x28, ALL, { 0xE000, 0xE000, 0xE000 } },
	{ MIU_DIG2, 0x29, ALL, { 0x0000, 0x0000, 0x0000 } },
	{ MIU_DIG2, 0x2A, ALL, { 0x0900, 0x0D00, 0x0E00 } },
	{ MIU_DIG2, 0x40, ALL, { 0x0000, 0x0000, 0x0040 } },
	{ MIU_DIG2, 0x43, ALL, { 0x0000, 0x0000, 0x0000 } },
	{ MIU_DIG2, 0x7F, ALL, { 0x0000, 0x0000, 0x0000 } },
	{ MIU_ANA2, 0x30, ALL, { 0x0000, 0x0000, 0x0000 } },
	{ MIU_ANA2, 0x31, ALL, { 0x0000, 0x0000, 0x0000 } },
	{ MIU_ANA2, 0x32, ALL, { 0x0000, 0x0000, 0x0000 } },
	{ MIU_ANA2, 0x33, ALL, { 0x0030, 0x0030, 0x0030 } },
	{ MIU_ANA2, 0x34, ALL, { 0x5000, 0x5000, 0x5000 } },
	{ MIU_ANA, 0x01, ALL, { 0xAAAA, 0xAAAA, 0xAAAA } },
	{ MIU_ANA, 0x02, ALL, { 0x0000, 0x0080, 0x0008 } },
	{ MIU_ANA, 0x05, ALL, { 0x1100, 0x2200, 0x2200 } },
	{ MIU_ANA, 0x07, ALL, { 0x008F, 0x0097, 0x0099 } },
	{ MIU_ANA, 0x17, ALL, { 0x1122, 0x1122, 0x1122 } },
	{ MIU_ANA, 0x1C, ALL, { 0x0077, 0x0077, 0x0077 } },
	{ MIU_ANA, 0x1D, ALL, { 0x5050, 0x6066, 0x6063 } },
	{ MIU_ANA, 0x1E, ALL, { 0x9111, 0x9422, 0x9222 } },
	{ MIU_ANA, 0x1F, ALL, { 0x1111, 0xA044, 0xA022 } },
	{ MIU_ANA, 0x24, ALL, { 0x0077, 0x0077, 0x0077 } },
	{ MIU_ANA, 0x25, ALL, { 0x0000, 0x6060, 0x6060 } },
	{ MIU_ANA, 0x26, ALL, { 0x0011, 0x0044, 0x0022 } },
	{ MIU_ANA, 0x27, ALL, { 0x0011, 0x0044, 0x0022 } },
	{ MIU_ANA, 0x28, ALL, { 0x1111, 0x1111, 0x1111 } },
	{ MIU_ANA, 0x29, ALL, { 0x0000, 0x000C, 0x000A } },
	{ MIU_ANA, 0x36, ALL, { 0x0808, 0x0808, 0x0808 } },
	{ MIU_ANA, 0x37, ALL, { 0x0808, 0x0808, 0x0808 } },
	{ MIU_ANA, 0x3A, ALL, { 0x0404, 0x0404, 0x0303 } },
	{ MIU_ANA, 0x3B, ALL & ~(1 << DDR3_256M), { 0x0404, 0x0404, 0x0000 } },
	{ MIU_ANA, 0x4A, ALL, { 0x1317, 0x1313, 0x1715 } },
	{ MIU_ANA, 0x50, ALL, { 0x6466, 0x4045, 0x3033 } },
	{ MIU_ANA, 0x51, ALL, { 0x6666, 0x5453, 0x5343 } },
	{ MIU_ANA, 0x52, ALL, { 0x1112, 0x6555, 0x1110 } },
	{ MIU_ANA, 0x53, ALL, { 0x4112, 0x6666, 0x5344 } },
	{ MIU_ANA, 0x54, ALL, { 0x1111, 0x1111, 0x1111 } },
	{ MIU_ANA, 0x55, ALL, { 0x1111, 0x1111, 0x1111 } },
	{ MIU_ANA, 0x56, ALL, { 0x1111, 0x1111, 0x1111 } },
	{ MIU_ANA, 0x57, ALL, { 0x1111, 0x1111, 0x1111 } },
	{ MIU_ANA, 0x5B, ALL, { 0x0000, 0x0000, 0x0000 } },
	{ MIU_ANA, 0x5C, ALL, { 0x1111, 0x4444, 0x2222 } },
	{ MIU_ANA, 0x5D, ALL, { 0x0111, 0x0444, 0x0222 } },
	{ MIU_ANA, 0x5E, ALL, { 0x0111, 0x0444, 0x0222 } },
	{ MIU_ANA, 0x5F, ALL, { 0x0111, 0x0444, 0x0222 } },
	{ MIU_ANA, 0x68, ALL, { 0x4444, 0x4444, 0x4433 } },
	{ MIU_ANA, 0x69, ALL, { 0x4444, 0x4444, 0x4433 } },
	{ MIU_ANA, 0x6A, ALL, { 0x4444, 0x5555, 0x3444 } },
	{ MIU_ANA, 0x6B, ALL, { 0x4444, 0x5555, 0x4443 } },
	{ MIU_ANA, 0x6C, ALL, { 0x0044, 0x0054, 0x0044 } },
	{ MIU_ANA, 0x70, ALL, { 0x5555, 0x5555, 0x4433 } },
	{ MIU_ANA, 0x71, ALL, { 0x5555, 0x5555, 0x4433 } },
	{ MIU_ANA, 0x72, ALL, { 0x5555, 0x5555, 0x3444 } },
	{ MIU_ANA, 0x73, ALL, { 0x5555, 0x5555, 0x4443 } },
	{ MIU_ANA, 0x74, ALL, { 0x0055, 0x0055, 0x0044 } },
};

static const uint8_t dll_steps[] = { 0xCB, 0xCF, 0xCB, 0xC3, 0xCB, 0xC3, 0xCB, 0xC2, 0xC0 };

static void clients(uint16_t first, uint16_t other, uint16_t last)
{
	w16(DIG(0x23), first);
	w16(DIG(0x33), other);
	w16(DIG(0x43), other);
	w16(DIG(0x53), other);
	w16(ANA2(0x03), other);
	w16(ANA2(0x13), other);
	w16(ANA2(0x73), last);
}

static void fifo_reset(void)
{
	w16(ANA(0x0F), 0x05);
	w16(ANA(0x0F), 0x0F);
	w16(ANA(0x0F), 0x05);
}

static void pll_init(uint16_t pll)
{
	w8(REG(MIUPLL, 0x01) + 1, 0);
	w8x2(REG(MIUPLL, 0x02), 0);
	w8x2(REG(MIUPLL, 0x03), pll);
	w8x2(REG(MIUPLL, 0x04), 0x0010);
}

static void phy_init(const struct ddr_type *t)
{
	unsigned int i;

	w16(ANA(0x31), 0x007F);
	w16(ANA(0x32), 0xF000);
	for (i = 0; i < sizeof(dll_steps); i++)
		w16(ANA(0x30), dll_steps[i]);
	w16(ANA(0x30), 0x33C8);
	w16(ANA(0x38), 0);
	w16(ANA(0x4C), 0);
	w16(ANA(0x4D), 0);
	w16(ANA(0x48), 0xF0F1);
	w16(ANA(0x38), 0x0800);
	w16(DIG(0x16), 0x8021);
	w16(DIG(0x7E), 0x951A);
	for (i = 0x29; i <= 0x59; i += 0x10)
		w16(DIG(i), 0xFFFF);
	w16(ANA2(0x09), 0xFFFF);
	w16(ANA2(0x19), 0xFFFF);
	for (i = 0x20; i <= 0x50; i += 0x10)
		w16(DIG(i), 0x8015);
	w16(ANA2(0x00), 0x8015);
	w16(ANA2(0x10), 0x8015);
	w16(ANA(0x45), 0x0001);
	w16(ANA(0x38), 0x0800);
	w16(ANA(0x2C), 0x0A0A);
	for (i = 0x2D; i <= 0x2F; i++)
		w16(ANA(i), 0xAAAA);
	w16(ANA(0x0D), 0x8000);
	w16(ANA(0x0E), 0x0020);
	w16(ANA(0x04), 0x003F);
	fifo_reset();
	w16(DIG(0x0F), 0x8C01);
	w16(DIG(0x0F), 0x8C00);
	w16(ANA(0x00), 0x2010);
	w16(ANA(0x00), 0);
	w16(ANA(0x0C), 0);
	w16(ANA(0x3E), 0);
	w16(ANA(0x2A), t->clock);
	fifo_reset();
	w16(ANA(0x00), t->mode);
}

static void dram_start(const struct ddr_type *t)
{
	w16(DIG(0x00), 0);
	delay_ticks(TICKS_1MS);
	w16(DIG(0x00), 0x08);
	w16(DIG(0x00), 0x0C);
	delay_ticks(TICKS_1MS);
	w16(DIG(0x00), 0x0E);
	delay_ticks(TICKS_1MS);
	w16(DIG(0x00), t->reset);
	delay_ticks(TICKS_1MS);
	delay_ticks(t->last[0]);
	delay_ticks(t->last[1]);
	fifo_reset();
}

void ddr_init(const struct board *b)
{
	const struct ddr_type *t = &types[b->ddr];
	unsigned int i;

	pll_init(b->pll);
	for (i = 0; i < 4; i++)
		w16(DIG(0x0F), 0x0C00 | (i == 3));
	clients(0xFFFE, 0xFFFF, 0xFFFE);
	w16(ANA(0x3C), 1);
	delay_ticks(t->power);
	w16(ANA(0x12), 0x1000);
	delay_ticks(TICKS_1MS);
	w16(ANA(0x12), 0);
	delay_ticks(TICKS_1MS);
	w16(ANA(0x1B), 0x0400);
	w16(ANA(0x1A), 0x2004);
	w16(ANA(0x45), 0x0001);
	w16(ANA(0x18), t->synth);
	w16(ANA(0x19), t->synth >> 16);
	delay_ticks(t->settle);
	for (i = 0; i < ARRAY_SIZE(setup); i++) {
		uint16_t v = setup[i].val[b->ddr];

		if (!(setup[i].types >> b->ddr & 1))
			continue;
		if (b->line == LINE_XM && b->ddr == DDR2_64M &&
		    setup[i].bank == MIU_ANA && setup[i].reg == 0x05)
			v = 0;
		w16(REG(setup[i].bank, setup[i].reg), v);
	}
	phy_init(t);
	dram_start(t);
	w16(DIG(0x23), 0x7FFE);
	w16(ANA2(0x73), 0xFFFA);
	w16(DIG(0x7F), 0xA0E1);
	w16(DIG(0x7F), 0x80E1);
	w16(DIG(0x78), 0);
}

struct drive {
	uint8_t msb, reg, lo;
};

static const struct drive drive_p[] = {
	{ 14, 0x2C, 8 }, { 8, 0x2F, 0 }, { 10, 0x2F, 4 }, { 12, 0x2F, 8 }, { 13, 0x2F, 12 },
};

static const struct drive drive_n[] = {
	{ 6, 0x2C, 0 }, { 0, 0x2E, 0 }, { 2, 0x2E, 4 }, { 4, 0x2E, 8 }, { 5, 0x2E, 12 },
};

static void drive_step(const struct drive *d, unsigned int step)
{
	static const int8_t steps[] = { 0, -1, -2, -3, 0, 1, 2, 3 };
	unsigned int i;
	int v;

	for (i = 0; i < ARRAY_SIZE(drive_p); i++, d++) {
		v = (r16(ANA(d->reg)) >> d->lo & 0xF) | (r16(DRIVE_MSB) >> d->msb & 1) << 4;
		v += steps[step];
		v = v < 0 ? 0 : v > 31 ? 31 : v;
		rmw16(DRIVE_MSB, 1u << d->msb, (v >> 4) << d->msb);
		rmw16(ANA(d->reg), 0xF << d->lo, (v & 0xF) << d->lo);
	}
}

void ddr_trim(void)
{
	uint32_t zq_n = fuse(3), p = fuse(2);

	if (zq_n >> 27 & 1)
		rmw16(ANA(0x58), 0x7E00, (zq_n >> 21 & 0x3F) << 9);
	if (p >> 31)
		drive_step(drive_p, p >> 28 & 7);
	if (zq_n >> 31)
		drive_step(drive_n, zq_n >> 28 & 7);
}

void ddr_bandwidth(void)
{
	static const struct {
		uint8_t reg;
		uint16_t val;
	} group[] = {
		{ 0x20, 0x8015 }, { 0x21, 0x2008 }, { 0x22, 0x0400 }, { 0x24, 0xFFFF },
		{ 0x25, 0x3210 }, { 0x26, 0x7654 }, { 0x27, 0xBA98 }, { 0x28, 0xFEDC },
	}, other[] = {
		{ 0x70, 0x0002 }, { 0x71, 0x001E }, { 0x74, 0x0018 }, { 0x75, 0x4008 },
		{ 0x76, 0x0202 }, { 0x7C, 0xFFE1 },
	};
	unsigned int g, i;

	for (g = 0; g < 4; g++) {
		for (i = 0; i < ARRAY_SIZE(group); i++)
			w8x2(DIG(group[i].reg + (g << 4)), group[i].val);
		if (!g)
			w8x2(DIG(0x2E), 0);
	}
	w8x2(DIG(0x7F), 0x80E1);
	for (i = 0; i < ARRAY_SIZE(other); i++)
		w8x2(ANA2(other[i].reg), other[i].val);
}

void ddr_open(void)
{
	unsigned int i;

	for (i = 0x23; i <= 0x53; i += 0x10)
		w16(DIG(i), 0);
	w16(ANA2(0x13), 0);
	w16(ANA2(0x73), 0);
	w16(DIG(0x0F), 0x8C08);
}

uint32_t ddr_size(void)
{
	static const struct {
		uint8_t at_mib, tag, look_mib, look_tag, code;
		uint16_t mib;
	} probe[] = {
		{ 0, 0x11, 0, 0x11, 9, 512 },
		{ 32, 0x33, 128, 0x44, 8, 256 },
		{ 64, 0x22, 64, 0x22, 7, 128 },
		{ 128, 0x44, 32, 0x33, 6, 64 },
		{ 0xFF, 0x88, 0, 0x88, 5, 32 },
	};
	unsigned int i;
	uint32_t at;

	for (i = 0; i < ARRAY_SIZE(probe); i++) {
		at = probe[i].at_mib == 0xFF ? 256 : probe[i].at_mib;
		*(volatile uint32_t *)(DRAM_BASE + (at << 20)) = probe[i].tag * 0x01010101u;
	}
	for (i = 0; i < ARRAY_SIZE(probe); i++) {
		at = DRAM_BASE + ((uint32_t)probe[i].look_mib << 20);
		if (*(volatile uint32_t *)at == probe[i].look_tag * 0x01010101u) {
			rmw16(DIG(0x69), 0xF000, probe[i].code << 12);
			return (uint32_t)probe[i].mib << 20;
		}
	}
	return 0;
}

void ddr_bist_reset(void)
{
	rmw16(DIG(0x6F), 0, 1);
	rmw16(DIG(0x6F), 1, 0);
}

int ddr_bist(uint32_t size)
{
	uint16_t v;

	w16(DIG(0x70), 0);
	w16(DIG(0x71), 0);
	w16(DIG(0x72), 0xFFFF);
	w16(DIG(0x73), (size - 0x100001) >> 20);
	w16(DIG(0x74), 0x5AA5);
	w16(DIG(0x78), 0);
	w16(DIG(0x70), 1);
	do {
		v = r16(DIG(0x70));
	} while (!(v & 0x8000));
	if (v & 0x6000)
		return -1;
	w16(DIG(0x78), 0);
	w16(DIG(0x70), 0);
	return 0;
}

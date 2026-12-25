/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define PLL_266		0x022C
#define PLL_300		0x0232
#define PLL_468		0x0027

/* speed grade: what the controller's timings depend on */
struct ddr_rate {
	uint16_t dig_04[3], dig_08, dig_0a;
	uint16_t dig2_20[7], dig2_2a, dig2_40;
};

struct ddr_wiring {
	const char *name;
	const struct ddr_rate *rate;
	uint32_t synth;
	uint16_t dig_01, dig_03, dig_07, dig_14;
	uint8_t external, own_drive;
	uint8_t dig2_27, wr_level, ana_07;
	uint16_t ana_1c[4], ana_24[6];
	uint16_t rd_phase, rd_lane[2], rd_bit[8];
	uint16_t termination, wr_coarse;
	uint16_t wr_bit[4], wr_dqm, wr_bit2[4], wr_dqm2;
	uint16_t ana_0d;
};

struct ddr_board {
	uint8_t bond;
	const struct ddr_wiring *w;
	uint16_t mode, miupll;
	uint8_t odt;
};

static const struct ddr_rate rate_2133 = {
	.dig_04 = { 0x24EE, 0x3287, 0xE80A }, .dig_08 = 0x1124, .dig_0a = 0x8028,
	.dig2_20 = { 0x0E0E, 0x0724, 0x3208, 0x100A, 0x0E08, 0x0604, 0x052A },
	.dig2_2a = 0x0E00, .dig2_40 = 0x40,
};

#if CFG_DDR_SET == 3
static const struct ddr_rate rate_1866 = {
	.dig_04 = { 0x20DD, 0x2D76, 0xE7E9 }, .dig_08 = 0x1F14, .dig_0a = 0x8020,
	.dig2_20 = { 0x0D0D, 0x0620, 0x2D07, 0x0E09, 0x0E07, 0x0504, 0x0528 },
	.dig2_2a = 0x0D00, .dig2_40 = 0,
};

static const struct ddr_wiring internal = {
	.name = "DDR3-1866", .rate = &rate_1866, .synth = 0x1E8F5C,
	.dig_01 = 0x02A3, .dig_03 = 0x1570, .dig_07 = 0x4096, .dig_14 = 0xB0,
	.dig2_27 = 0x96, .wr_level = 0x22, .ana_07 = 0x97,
	.wr_coarse = 0x2222,
	.ana_1c = { 0x0077, 0x6063, 0x9422, 0xA044 },
	.ana_24 = { 0x0077, 0x6060, 0x0022, 0x0022, 0x1111, 0x000B },
	.rd_phase = 0x0606, .rd_lane = { 0x1315 },
	.rd_bit = { 0x4443, 0x4343, 0x4333, 0x2423, 0x1111, 0x1111, 0x1111, 0x1111 },
	.termination = 0x4444,
	.wr_bit = { 0x4444, 0x4444, 0x4444, 0x4444 }, .wr_dqm = 0x44,
	.wr_bit2 = { 0x4444, 0x4444, 0x4444, 0x4444 }, .wr_dqm2 = 0x44,
	.ana_0d = 0x8000,
};
#else
static const struct ddr_wiring internal = {
	.name = "DDR3-2133", .rate = &rate_2133, .synth = 0x1A67D7,
	.dig_01 = 0x02A3, .dig_03 = 0x1680, .dig_07 = 0xC0AB, .dig_14 = 0xC0,
	.own_drive = SET(1, 0, 0, 0),
	.dig2_27 = 0xAB, .wr_level = 0x22, .ana_07 = 0x99,
	.wr_coarse = 0x2222,
	.ana_1c = { 0x0077, 0x6063, 0x9222, 0xA022 },
	.ana_24 = { 0x0077, 0x6060, 0x0022, 0x0022, 0x1111, 0x000B },
	.rd_phase = 0x0606, .rd_lane = { 0x1516 },
	.rd_bit = { 0x2223, 0x1212, 0x1222, 0x2122, 0x1111, 0x1111, 0x1111, 0x1111 },
	.termination = 0x2222,
	.wr_bit = { 0x4444, 0x4444, 0x4444, 0x4444 }, .wr_dqm = 0x44,
	.wr_bit2 = { 0x4444, 0x4444, 0x4444, 0x4444 }, .wr_dqm2 = 0x44,
	.ana_0d = 0x8000,
};
#endif

static const struct ddr_wiring internal_11 = {
	.name = "DDR3-2133", .rate = &rate_2133, .synth = 0x1A67D7,
	.dig_01 = 0x02A3, .dig_03 = 0x1680, .dig_07 = 0xC0AB, .dig_14 = 0xC0,
	.own_drive = SET(1, 0, 0, 0),
	.dig2_27 = 0xAB, .wr_level = 0x22, .ana_07 = 0x99,
	.wr_coarse = 0x2222,
	.ana_1c = { 0x0077, 0x6063, 0x9222, 0xA022 },
	.ana_24 = { 0x0077, 0x6060, 0x0022, 0x0022, 0x1111, 0x000B },
	.rd_phase = 0x0404, .rd_lane = { 0x1515 },
	.rd_bit = { 0x1220, 0x2221, 0x1000, 0x0001, 0x1111, 0x1111, 0x1111, 0x1111 },
	.termination = 0x2222,
	.wr_bit = { 0x4444, 0x4444, 0x4444, 0x4444 }, .wr_dqm = 0x44,
	.wr_bit2 = { 0x4444, 0x4444, 0x4444, 0x4444 }, .wr_dqm2 = 0x44,
	.ana_0d = 0x8000,
};

static const struct ddr_wiring internal_10 = {
	.name = "DDR3-2133", .rate = &rate_2133, .synth = 0x1A67D7,
	.dig_01 = 0x02A3, .dig_03 = 0x1680, .dig_07 = 0xC0AB, .dig_14 = 0xC0,
	.dig2_27 = 0xAB, .wr_level = 0x22, .ana_07 = 0x99,
	.wr_coarse = 0x1111,
	.ana_1c = { 0x0077, 0xB0B8, 0x9222, 0xA022 },
	.ana_24 = { 0x0077, 0xB0B0, 0x0022, 0x0022, 0x1111, 0x000B },
	.rd_phase = 0x0404, .rd_lane = { 0x1818, 0x1717 },
	.rd_bit = { 0x1010, 0x0111, 0x2100, 0x0000, 0x1111, 0x1111, 0x1111, 0x1111 },
	.termination = 0x2222,
	.wr_bit = { 0x5555, 0x5555, 0x5555, 0x5555 }, .wr_dqm = 0x55,
	.wr_bit2 = { 0x5555, 0x5555, 0x5555, 0x5555 }, .wr_dqm2 = 0x55,
	.ana_0d = 0x8111,
};

static const struct ddr_wiring external_26 = {
	.name = "external DDR3", .rate = &rate_2133, .synth = 0x1EA229, .external = 1,
	.dig_01 = 0x02A3, .dig_03 = 0x1670, .dig_07 = 0xC0F4, .dig_14 = 0x50,
	.own_drive = 1,
	.dig2_27 = 0x18, .wr_level = 0x33, .ana_07 = 0x9B,
	.wr_coarse = 0x2222,
	.ana_1c = { 0x2277, 0xA0A6, 0x9321, 0xB133 },
	.ana_24 = { 0x2277, 0xA0A6, 0x0021, 0x0033, 0x1122, 0x0077 },
	.rd_phase = 0x0606, .rd_lane = { 0x0002, 0x0001 },
	.rd_bit = { 0xA293, 0x6385, 0x0000, 0x0000, 0x3662, 0x5847, 0x0000, 0x0000 },
	.termination = 0x3333,
	.wr_bit = { 0x4444, 0x4444, 0x3333, 0x3333 }, .wr_dqm = 0x34,
	.wr_bit2 = { 0x4444, 0x4444, 0x5555, 0x4444 }, .wr_dqm2 = 0x54,
	.ana_0d = 0x8333,
};

static const struct ddr_wiring external_27 = {
	.name = "external DDR3", .rate = &rate_2133, .external = 1,
	.synth = SET(0x1A67D7, 0x1A67D7, 0x1A67D7, 0x1E8F5C),
	.dig_01 = 0x02A7, .dig_03 = 0x1680, .dig_07 = 0xC118, .dig_14 = 0x50,
	.own_drive = SET(1, 0, 0, 0),
	.dig2_27 = 0x18, .wr_level = 0x33, .ana_07 = 0x9B,
	.wr_coarse = SET(0x3232, 0x3232, 0x2232, 0x2232),
	.ana_1c = { 0x2277, 0x7066, 0x9322, 0xB133 },
	.ana_24 = { 0x3277, 0x7036, 0x0022, 0x0033, 0x1122, SET(0x66, 0x66, 0x83, 0x83) },
	.rd_phase = 0x0707,
#if CFG_DDR_SET < 2
	.rd_lane = { 0x1414, 0x1215 },
	.rd_bit = { 0x0121, 0x1111, 0x2130, 0x4221, 0x2120, 0x3333, 0x4021, 0x2131 },
	.wr_bit = { 0x3555, 0x5555, 0x4444, 0x4444 }, .wr_dqm = 0x45,
	.wr_bit2 = { 0x5555, 0x5555, 0x4444, 0x4444 }, .wr_dqm2 = 0x45,
#else
	.rd_lane = { 0x1300, 0x1414 },
	.rd_bit = { 0x2460, 0x3556, 0x1120, 0x3021, 0x5216, 0x5553, 0x2120, 0x7232 },
	.wr_bit = { 0x3444, 0x4444, 0x3333, 0x3333 }, .wr_dqm = 0x34,
	.wr_bit2 = { 0x4444, 0x4454, 0x5555, 0x5555 }, .wr_dqm2 = 0x54,
#endif
	.termination = 0x3333, .ana_0d = 0x8333,
};

static const struct ddr_board boards[] = {
	{ 0x00, &internal, SET(0x0A, 0x02, 0x02, 0x02),
	  SET(PLL_300, PLL_300, PLL_266, PLL_300), SET(1, 0, 0, 1) },
	{ 0x01, &internal, SET(0x0C, 0x04, 0x04, 0x04),
	  SET(PLL_300, PLL_300, PLL_266, PLL_300), SET(1, 0, 0, 1) },
	{ 0x10, &internal_10, 0x02, PLL_266, 0 },
	{ 0x11, &internal_11, SET(0x0C, 0x04, 0x04, 0x04), PLL_266, 0 },
	{ 0x26, &external_26, 0x00, PLL_300, 0 },
	{ 0x27, &external_27, 0x00, PLL_468, 0 },
	{ 0x30, &internal, SET(0x0A, 0x02, 0x02, 0x02),
	  SET(PLL_300, PLL_300, PLL_266, PLL_300), 0 },
	{ 0x31, &internal, SET(0x0C, 0x04, 0x04, 0x04),
	  SET(PLL_300, PLL_300, PLL_266, PLL_300), 0 },
};

static const uint32_t group_bases[] = {
	DIG(0x20), DIG(0x30), DIG(0x40), DIG(0x50),
	REG(MIU_ANA2, 0x00), REG(MIU_ANA2, 0x10),
};

static void ana(unsigned int n, uint16_t v)
{
	w16(ANA(n), v);
}

static void dig(unsigned int n, uint16_t v)
{
	w16(DIG(n), v);
}

static void dig2(unsigned int n, uint16_t v)
{
	w16(REG(MIU_DIG2, n), v);
}

static void write_seq(uint32_t to, const uint16_t *v, unsigned int count)
{
	for (; count--; to += 4)
		w16(to, *v++);
}

static void groups_write(unsigned int n, uint16_t v)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(group_bases); i++)
		w16(group_bases[i] + (n << 2), v);
}

void clients_mask(uint16_t group0, uint16_t others)
{
	unsigned int i;

	w16(group_bases[0] + (3 << 2), group0);
	for (i = 1; i < 4; i++)
		w16(group_bases[i] + (3 << 2), others);
}

void fifo_reset(void)
{
	ana(0x0F, 0x5);
	ana(0x0F, 0xF);
	ana(0x0F, 0x5);
}

static void phy_power_up(const struct ddr_wiring *w)
{
	ana(0x3C, 1);
	delay_ticks(TICKS_1MS);
	ana(0x12, 0x1000);
	delay_ticks(TICKS_1MS);
	ana(0x12, 0);
	delay_ticks(TICKS_1MS);
	ana(0x1B, 0x0400);
	ana(0x1A, 0x2004);
	ana(0x45, 1);
	ana(0x18, w->synth);
	ana(0x19, w->synth >> 16);
	delay_ticks(TICKS_1MS);
	ana(0x11, 4);
	ana(0x16, 0x0114);
	ana(0x44, 0x11);
}

static void controller_timing(const struct ddr_wiring *w, int resume)
{
	const struct ddr_rate *r = w->rate;
	unsigned int i;

	dig(0x01, w->dig_01 | (resume ? 0xF000 : 0));
	dig(0x02, 0x55);
	dig(0x03, w->dig_03);
	write_seq(DIG(0x04), r->dig_04, 3);
	dig(0x07, w->dig_07);
	dig(0x08, r->dig_08);
	dig(0x09, 0x4004);
	dig(0x0A, r->dig_0a);
	dig(0x0B, 0xC000);
	dig(0x14, w->dig_14);
	if (w->external)
		dig(0x6B, 2);
	dig2(0x11, 3);
	write_seq(REG(MIU_DIG2, 0x20), r->dig2_20, 7);
	dig2(0x27, w->external << 8 | w->dig2_27);
	dig2(0x28, 0xE000);
	dig2(0x29, 0);
	dig2(0x2A, r->dig2_2a);
	dig2(0x40, r->dig2_40);
	dig2(0x43, 0);
	dig2(0x7F, 0);
	for (i = 0; i < 3; i++)
		w16(REG(MIU_ANA2, 0x30 + i), 0);
	w16(REG(MIU_ANA2, 0x33), 0x30);
	w16(REG(MIU_ANA2, 0x34), 0x5000);
}

static void phy_setup(const struct ddr_wiring *w)
{
	unsigned int i;

	ana(0x01, 0xAAAA);
	ana(0x02, 8);
	ana(0x05, w->wr_level << 8);
	ana(0x07, w->ana_07);
	ana(0x17, w->wr_coarse);
	write_seq(ANA(0x1C), w->ana_1c, 4);
	write_seq(ANA(0x24), w->ana_24, 6);
	ana(0x36, 0x0808);
	ana(0x37, 0x0808);
	ana(0x3A, w->rd_phase);
	ana(0x3B, w->rd_phase);
	ana(0x4A, w->rd_lane[0]);
	if (w->rd_lane[1])
		ana(0x4B, w->rd_lane[1]);
	write_seq(ANA(0x50), w->rd_bit, 8);
	ana(0x5B, 0);
	ana(0x5C, w->termination);
	for (i = 0x5D; i < 0x60; i++)
		ana(i, w->termination >> 4);
	write_seq(ANA(0x68), w->wr_bit, 4);
	ana(0x6C, w->wr_dqm);
	write_seq(ANA(0x70), w->wr_bit2, 4);
	ana(0x74, w->wr_dqm2);
}

static void dll_start(void)
{
	static const uint8_t seq[] = {
		0xCB, 0xCF, 0xCB, 0xC3, 0xCB, 0xC3, 0xCB, 0xC2, 0xC0,
	};
	unsigned int i;

	ana(0x31, 0x7F);
	ana(0x32, 0xF000);
	for (i = 0; i < ARRAY_SIZE(seq); i++)
		ana(0x30, seq[i]);
	ana(0x30, 0x33C8);
	ana(0x38, 0);
	ana(0x4C, 0);
	ana(0x4D, 0);
	ana(0x48, 0xF0F1);
	ana(0x38, 0x0800);
}

static void groups_setup(void)
{
	unsigned int i;

	dig(0x16, 0x8021);
	dig(0x7E, 0x951A);
	for (i = 0; i < ARRAY_SIZE(group_bases); i++)
		w16(group_bases[i] + (9 << 2), i == 3 ? 0 : 0xFFFF);
	groups_write(0, 0x8015);
}

static void pads_enable(const struct ddr_board *b, int resume)
{
	const struct ddr_wiring *w = b->w;
	unsigned int i;

	ana(0x45, 1);
	ana(0x38, 0x0800);
	ana(0x2C, 0x0A0A);
	for (i = 0x2D; i < 0x30; i++)
		ana(i, 0xAAAA);
	ana(0x0D, w->ana_0d);
	ana(0x0E, 0x20);
	ana(0x04, resume ? 0 : 0x3F);
	fifo_reset();
	dig(0x0F, 0x8C01);
	dig(0x0F, 0x8C00);
	if (resume) {
		resume_drive();
	} else if (w->own_drive) {
		ana(0x00, 8);
		ana(0x0C, 0x2000);
	} else {
		ana(0x00, 0x2010);
		ana(0x00, 0);
		ana(0x0C, 0);
	}
	ana(0x3E, 0);
	ana(0x2A, resume ? 0xC070 : 0xC000);
	fifo_reset();
	ana(0x00, resume ? b->mode | 0x6018 : b->mode);
}

static void dram_power_up(void)
{
	dig(0x00, 0x0);
	delay_ticks(TICKS_1MS);
	dig(0x00, 0x8);
	dig(0x00, 0xC);
	delay_ticks(TICKS_1MS);
	dig(0x00, 0xE);
	delay_ticks(TICKS_1MS);
}

static void clients_open(void)
{
	unsigned int i;

	for (i = 0; i < 3; i++)
		delay_ticks(TICKS_1MS);
	fifo_reset();
	dig(0x23, 0x7FFE);
	w16(REG(MIU_ANA2, 0x73), 0xFFFA);
	dig(0x7F, 0xA0E1);
	dig(0x7F, 0x80E1);
	dig(0x78, 0);
}

struct pad_code {
	uint8_t reg, shift, msb;
};

static __attribute__((noinline, noclone)) int step_code(int code, int delta)
{
	int v = code + delta;

	if (code < 16 && v > 15)
		v += 6;
	else if (code > 15 && v < 16)
		v -= 6;
	return v < 0 ? 0 : v > 31 ? 31 : v;
}

static void pads_adjust(const struct pad_code *p, unsigned int sel)
{
	static const int8_t deltas[8] = { 0, -2, -4, -6, 0, 2, 4, 6 };
	unsigned int i;

	for (i = 0; i < 7; i++, p++) {
		uint32_t lo = ANA(p->reg), hi = ANA(0x6F);
		int code = (r16(lo) >> p->shift & 0xF) |
			   (r16(hi) >> p->msb & 1) << 4;

		code = step_code(code, deltas[sel]);
		rmw16(lo, 0xF << p->shift, (code & 0xF) << p->shift);
		rmw16(hi, 1 << p->msb, (code >> 4) << p->msb);
	}
}

static void ddr_efuse_trim(void)
{
	static const struct pad_code group_a[7] = {
		{ 0x2C, 8, 14 }, { 0x2F, 0, 8 }, { 0x2F, 4, 10 }, { 0x2F, 8, 12 },
		{ 0x2F, 12, 13 }, { 0x2D, 8, 9 }, { 0x2D, 12, 11 },
	};
	static const struct pad_code group_b[7] = {
		{ 0x2C, 0, 6 }, { 0x2E, 0, 0 }, { 0x2E, 4, 2 }, { 0x2E, 8, 4 },
		{ 0x2E, 12, 5 }, { 0x2D, 0, 1 }, { 0x2D, 4, 3 },
	};

	if (efuse(0x55, 7, 7))
		rmw16(ANA(0x58), 0x7E00, efuse(0x55, 6, 1) << 9);
	if (efuse(0x55, 11, 11))
		pads_adjust(group_a, efuse(0x55, 10, 8));
	if (efuse(0x55, 15, 15))
		pads_adjust(group_b, efuse(0x55, 14, 12));
}

const struct ddr_board *ddr_init(unsigned int bond, int resume)
{
	const struct ddr_board *b = boards;

	while (b->bond != bond)
		if (++b == boards + ARRAY_SIZE(boards))
			return 0;
	resume = CFG_RESUME && resume && bond != 0x10 && bond != 0x26;
	dig(0x0F, 0x0C00);
	dig(0x0F, 0x0C00);
	dig(0x0F, 0x0C00);
	dig(0x0F, 0x0C01);
	clients_mask(0xFFFE, 0xFFFF);
	w16(REG(MIU_ANA2, 0x03), 0xFFFF);
	w16(REG(MIU_ANA2, 0x13), 0xFFFF);
	w16(REG(MIU_ANA2, 0x73), 0xFFFE);
	phy_power_up(b->w);
	controller_timing(b->w, resume);
	phy_setup(b->w);
	dll_start();
	groups_setup();
	pads_enable(b, resume);
	dram_power_up();
	dig(0x00, b->w->rate->dig2_40 ? 0x1F : 0x0F);
	clients_open();
	if (resume)
		resume_exit();
	ddr_efuse_trim();
	if (b->odt) {
		rmw16(ANA(0x44), 0x10, 0);
		rmw16(ANA(0x45), 0, 0x200);
	}
	print("DDR:   ");
	print(b->w->name);
	print(resume ? ", resume\r\n" : "\r\n");
	return b;
}

void miupll_init(const struct ddr_board *b)
{
	w8x2(REG(MIUPLL, 2), 0);
	w8x2(REG(MIUPLL, 3), b->miupll);
	w8x2(REG(MIUPLL, 4), 0x10);
	w8(REG(MIUPLL, 1) + 1, 0);
	delay_ticks(TICKS_250US);
}

void ddr_open(void)
{
	clients_mask(0, 0);
	w16(REG(MIU_ANA2, 0x13), 0);
	w16(REG(MIU_ANA2, 0x73), 0);
	dig(0x0F, 0x8C08);
}

void ddr_restart(void)
{
	delay_ticks(TICKS_1MS);
	dig(0x00, 0x0);
	delay_ticks(TICKS_1MS / 2);
	dig(0x00, 0x8);
	delay_ticks(TICKS_100US);
	dig(0x00, 0xC);
	delay_ticks(TICKS_1MS / 2);
	dig(0x00, 0xE);
	delay_ticks(TICKS_1MS / 2);
	dig(0x00, 0xF);
	delay_ticks(TICKS_1MS);
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define UNFUSED		(CFG_DDR_SET == 4 ? 1 : 2)

struct ddr_speed {
	const char *name;
	uint32_t synth;
	uint16_t dig[11];
	uint16_t dig_14, dig_69;
	uint16_t timing[11];
	uint16_t ana_02, ana_07, ana_25, ana_2a;
	uint8_t ddr2, spread;
};

struct ddr_delays {
	uint16_t ana_1e, ana_1f, ana_27, ana_5c;
};

struct ddr_board {
	uint8_t type, external;
	const struct ddr_speed *speed;
	const struct ddr_delays *delays;
	uint16_t ana_05, wr_coarse, ana_1d, ana_1d_late, ana_28, ana_29;
	uint16_t rd_phase[2];
	uint16_t rd_lane, rd_bit[4];
	uint16_t wr_bit[4], wr_dqm;
	uint16_t drive[3];
	uint16_t mode;
};

#define DDR2_DIG(size, col) { size, 0x000D, 0x1B28, 0x1E99, col, 0x9598, 0x4046, \
			      0x0003, 0x4004, 0x8000, 0xC000 }
#define DDR2_TIMING(rfc) { 0x0909, rfc, 0x2707, 0x0908, 0x0905, 0x0304, 0x0528, \
			   0x0046, 0xE000, 0x0000, 0x0900 }
#define DDR2_REST \
	.synth = 0x298000, .ddr2 = 1, .dig_14 = 0x20, \
	.ana_07 = 0x85, .ana_2a = 0x4000

#define DDR3_REST(lat) \
	.dig = { 0x03A3, 0x000E, lat, 0x20DD, 0x2D76, 0xE7E9, 0x4147, 0x1F14, \
		 0x4004, 0x8020, 0xC000 }, \
	.timing = { 0x0D0D, 0x0620, 0x2D07, 0x0E09, 0x0E07, 0x0504, 0x0528, \
		    0x0147, 0xE000, 0x0000, 0x0D00 }, \
	.dig_14 = 0x40, .ana_02 = 0x80, .ana_07 = 0x89, .ana_25 = 0x6060, \
	.ana_2a = 0xC000

static const struct ddr_speed ddr2_1333_small = {
	.name = "DDR2-1333, 256 Mbit", DDR2_REST, .dig_69 = 0x5000,
	.dig = DDR2_DIG(0x0352, 0x2775), .timing = DDR2_TIMING(0x051E),
};

static const struct ddr_speed ddr2_1333 = {
	.name = "DDR2-1333", DDR2_REST, .dig_69 = 0x6000,
	.dig = DDR2_DIG(0x0392, 0x2777), .timing = DDR2_TIMING(0x071E),
};

static const struct ddr_speed ddr3_1600 = {
	.name = "DDR3-1600", .synth = 0x228F5C, DDR3_REST(0x1630),
};

static const struct ddr_speed ddr3_1866 = {
	.name = "DDR3-1866", .synth = 0x1E8F5C, DDR3_REST(0x1538),
};

#if CFG_DDR_SET == 0
static const struct ddr_speed ddr3_1866_spread = {
	.name = "DDR3-1866, spread clock", .synth = 0x1EDB6E, .spread = 1,
	DDR3_REST(0x1538),
};
#define DDR3_SPREAD	(&ddr3_1866_spread)
#else
#define DDR3_SPREAD	(&ddr3_1866)
#endif

static const struct ddr_delays delays_ddr2 = { 0x9133, 0x1011, 0x33, 0x1111 };
static const struct ddr_delays delays_4 = { 0x9444, 0xA044, 0x44, 0x4444 };
#if DDR_SET_OLD
static const struct ddr_delays delays_3 = { 0x9333, 0x9033, 0x33, 0x3333 };
#endif

#include "boards.h"

static const struct {
	uint8_t type, same_as;
	const struct ddr_speed *speed;
} aliases[] = {
	{ 0x00, 0x01, &ddr2_1333_small },
	{ 0x04, 0x02, DDR3_SPREAD },
	{ 0x05, 0x03, DDR3_SPREAD },
	{ 0x30, 0x32, &ddr3_1600 },
#if CFG_DDR_SET == 3
	{ 0x07, 0x06, &ddr3_1866 },
	{ 0x08, 0x01, &ddr2_1333 },
#endif
};

static const uint32_t group_bases[] = {
	REG(MIU_DIG, 0x20), REG(MIU_DIG, 0x30), REG(MIU_DIG, 0x40),
	REG(MIU_DIG, 0x50), REG(MIU_ANA2, 0x00), REG(MIU_ANA2, 0x10),
};

static void ana(unsigned int n, uint16_t v)
{
	w16(REG(MIU_ANA, n), v);
}

static void ana2(unsigned int n, uint16_t v)
{
	w16(REG(MIU_ANA2, n), v);
}

static void dig(unsigned int n, uint16_t v)
{
	w16(REG(MIU_DIG, n), v);
}

static void dig2(unsigned int n, uint16_t v)
{
	w16(REG(MIU_DIG2, n), v);
}

static void ana_seq(unsigned int first, const uint16_t *v, unsigned int count)
{
	while (count--)
		ana(first++, *v++);
}

static void ana_fill(unsigned int first, unsigned int count, uint16_t v)
{
	while (count--)
		ana(first++, v);
}

static void groups_write(unsigned int n, uint16_t v)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(group_bases); i++)
		w16(group_bases[i] + (n << 2), v);
}

static void mask_all(uint16_t group0, uint16_t others, uint16_t extra)
{
	unsigned int i;

	w16(group_bases[0] + (3 << 2), group0);
	for (i = 1; i < ARRAY_SIZE(group_bases); i++)
		w16(group_bases[i] + (3 << 2), others);
	ana2(0x73, extra);
}

static void fifo_reset(void)
{
	ana(0x0F, 0x5);
	ana(0x0F, 0xF);
	ana(0x0F, 0x5);
}

int ddr_type(void)
{
	static const int8_t types[4][8] = {
		{ UNFUSED, UNFUSED, UNFUSED, UNFUSED, UNFUSED, UNFUSED, UNFUSED, UNFUSED },
		{ 0, 1, 6, -1, 2, 4, -1, -1 },
		{ -1, 8, 7, -1, 3, 5, -1, -1 },
		{ 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32 },
	};

	if (!DDR_TYPE_FUSED)
		return CFG_DDR_TYPE;
	return types[efuse(0x05, 11, 10)][efuse(0x05, 7, 5)];
}

static const struct ddr_board *find_board(int type, const struct ddr_speed **speed)
{
	unsigned int i;

	*speed = 0;
	for (i = 0; i < ARRAY_SIZE(aliases); i++) {
		if (aliases[i].type == type) {
			type = aliases[i].same_as;
			*speed = aliases[i].speed;
		}
	}
	for (i = 0; i < ARRAY_SIZE(boards); i++) {
		if (boards[i].type == type) {
			if (!*speed)
				*speed = boards[i].speed;
			return &boards[i];
		}
	}
	return 0;
}

static void phy_power_up(const struct ddr_speed *s)
{
	ana(0x3C, 1);
	delay_ticks(4 * TICKS_1MS);
	ana(0x12, 0x1000);
	delay_ticks(TICKS_1MS);
	ana(0x12, 0);
	delay_ticks(TICKS_1MS);
	ana(0x1B, 0x0400);
	ana(0x1A, 0x2004);
	ana(0x45, 1);
	if (s->spread) {
		ana(0x14, 0xC012);
		ana(0x15, 0x0460);
	}
	ana(0x18, s->synth);
	ana(0x19, s->synth >> 16);
	delay_ticks(30 * TICKS_1MS);
	ana(0x11, 4);
	ana(0x16, 0x0114);
}

static void controller_timing(const struct ddr_speed *s, int keep)
{
	unsigned int i;

	dig(0x01, s->dig[0] | (keep ? 0xF000 : 0));
	for (i = 1; i < ARRAY_SIZE(s->dig); i++)
		dig(1 + i, s->dig[i]);
	dig(0x14, s->dig_14);
	if (s->ddr2)
		dig(0x69, s->dig_69);
	dig2(0x11, 3);
	if (s->ddr2)
		dig2(0x1F, 0);
	for (i = 0; i < ARRAY_SIZE(s->timing); i++)
		dig2(0x20 + i, s->timing[i]);
	dig2(0x40, 0);
	dig2(0x43, 0);
	dig2(0x7F, 0);
	for (i = 0; i < 3; i++)
		ana2(0x30 + i, 0);
	ana2(0x33, 0x30);
	ana2(0x34, 0x5000);
}

static void phy_setup(const struct ddr_board *b, const struct ddr_speed *s)
{
	ana(0x01, 0xAAAA);
	ana(0x02, s->ana_02);
	ana(0x05, b->ana_05);
	ana(0x07, s->ana_07);
	ana(0x17, b->wr_coarse);
	ana(0x1C, 0x77);
	ana(0x1D, b->ana_1d);
	ana(0x1E, b->delays->ana_1e);
	ana(0x1F, b->delays->ana_1f);
	ana(0x24, 0x77);
	ana(0x25, s->ana_25);
	ana(0x26, 0x33);
	ana(0x27, b->delays->ana_27);
	ana(0x28, b->ana_28);
	ana(0x29, b->ana_29);
	ana(0x36, 0x0808);
	ana(0x37, 0x0808);
	if (b->rd_phase[0])
		ana(0x3A, b->rd_phase[0]);
	if (b->rd_phase[1])
		ana(0x3B, b->rd_phase[1]);
	ana(0x4A, b->rd_lane);
	ana_seq(0x50, b->rd_bit, 4);
	ana_fill(0x54, 4, 0x1111);
	ana(0x5B, 0);
	ana(0x5C, b->delays->ana_5c);
	ana_fill(0x5D, 3, b->delays->ana_5c & 0x0FFF);
	ana_seq(0x68, b->wr_bit, 4);
	ana(0x6C, b->wr_dqm);
	ana_fill(0x70, 4, 0x5555);
	ana(0x74, 0x55);
}

static void dll_start(void)
{
	static const uint16_t seq[] = {
		0xCB, 0xCF, 0xCB, 0xC3, 0xCB, 0xC3, 0xCB, 0xC2, 0xC0, 0x33C8,
	};
	unsigned int i;

	ana(0x31, 0x7F);
	ana(0x32, 0xF000);
	for (i = 0; i < ARRAY_SIZE(seq); i++)
		ana(0x30, seq[i]);
	ana(0x38, 0);
	ana(0x4C, 0);
	ana(0x4D, 0);
	ana(0x48, 0xF0F1);
	ana(0x38, 0x0800);
}

struct pad_code {
	uint8_t reg, shift, msb;
};

static __attribute__((noinline, noclone)) int step_code(int code, int delta)
{
	if (code >= 12 && code < 16)
		code += 10;
	else if (code >= 16 && code < 20)
		code -= 10;
	code += delta;
	return code < 0 ? 0 : code & 31;
}

static void pads_adjust(const struct pad_code *p, unsigned int sel)
{
	static const int8_t deltas[8] = { 0, -2, -4, 0, 0, 2, 4, 0 };
	unsigned int i;

	for (i = 0; i < 7; i++, p++) {
		uint32_t lo = REG(MIU_ANA, p->reg), hi = REG(MIU_ANA, 0x6F);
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
		{ 0x2C, 8, 14 }, { 0x2D, 8, 9 }, { 0x2D, 12, 11 },
		{ 0x2F, 0, 8 }, { 0x2F, 4, 10 }, { 0x2F, 8, 12 },
		{ 0x2F, 12, 13 },
	};
	static const struct pad_code group_b[7] = {
		{ 0x2C, 0, 6 }, { 0x2D, 0, 1 }, { 0x2D, 4, 3 },
		{ 0x2E, 0, 0 }, { 0x2E, 4, 2 }, { 0x2E, 8, 4 },
		{ 0x2E, 12, 5 },
	};

	if (efuse(0x0B, 11, 11))
		rmw16(REG(MIU_ANA, 0x58), 0x7E00, efuse(0x0B, 10, 5) << 9);
	if (efuse(0x09, 15, 15))
		pads_adjust(group_a, efuse(0x09, 14, 12));
	if (efuse(0x0B, 15, 15))
		pads_adjust(group_b, efuse(0x0B, 14, 12));
}

static void pads_enable(const struct ddr_board *b, const struct ddr_speed *s, int keep)
{
	uint16_t mode = keep ? 8 : 0;

	ana(0x45, 1);
	ana(0x38, 0x0800);
	ana(0x2C, b->drive[0]);
	ana(0x2D, b->drive[1]);
	ana(0x2E, b->drive[2]);
	ana(0x2F, b->drive[2]);
	if (b->ana_1d_late)
		ana(0x1D, b->ana_1d_late);
	ana(0x0D, s->ddr2 || b->external ? 0x8111 : 0x8000);
	ana(0x0E, 0x20);
	ddr_efuse_trim();
	ana(0x04, keep ? 0 : 0x3F);
	fifo_reset();
	dig(0x0F, 0x8C01);
	dig(0x0F, 0x8C00);
	ana(0x00, 0x2010 | mode);
	ana(0x00, mode);
	ana(0x0C, 0);
	ana(0x3E, 0);
	ana(0x2A, s->ana_2a | (keep ? 0x70 : 0));
	fifo_reset();
	ana(0x00, b->mode | mode);
}

static void dram_power_up(int odt)
{
	dig(0x00, 0x0);
	delay_ticks(TICKS_1MS);
	dig(0x00, 0x8);
	dig(0x00, 0xC);
	delay_ticks(TICKS_1MS);
	dig(0x00, 0xE);
	delay_ticks(TICKS_1MS);
	dig(0x00, odt ? 0x1F : 0x0F);
	delay_ticks(TICKS_1MS);
	delay_ticks(10 * TICKS_1MS);
	delay_ticks(10 * TICKS_1MS);
	fifo_reset();
}

const char *ddr_init(int type, int keep)
{
	const struct ddr_speed *s;
	const struct ddr_board *b = find_board(type, &s);

	if (!b)
		return 0;
	if (s->ddr2 || b->external)
		keep = 0;
	w8x2(REG(MIUPLL, 3), 0x022C);
	w8(REG(MIUPLL, 1) + 1, 0);
	delay_ticks(TICKS_100US);
	if (b->external)
		w8(REG(CLKGEN, 0x17), 0x18);

	dig(0x0F, 0x0C00);
	dig(0x0F, 0x0C00);
	dig(0x0F, 0x0C00);
	dig(0x0F, 0x0C01);
	mask_all(0xFFFE, 0xFFFF, 0xFFFE);
	phy_power_up(s);
	controller_timing(s, keep);
	phy_setup(b, s);
	dll_start();
	dig(0x16, 0x8021);
	dig(0x7E, 0x951A);
	groups_write(9, 0xFFFF);
	groups_write(0, 0x8015);
	pads_enable(b, s, keep);
	dram_power_up(s->ddr2 || b->external);
	dig(0x23, 0x7FFE);
	ana2(0x73, 0xFFFA);
	dig(0x7F, 0xA0E1);
	dig(0x7F, 0x80E1);
	dig(0x78, 0);
	if (b->external)
		ddr_read_calibrate();

	rmw8(REG(CLKGEN, 0x17), 0x10, 0);
	w8(REG(CLKGEN, 0x17), 0x0C);
	rmw8(REG(CLKGEN, 0x17), 0, 0x10);
	w8(REG(CLKGEN, 0x20), 4);
	return s->name;
}

void ddr_open(void)
{
	mask_all(0, 0, 0);
	dig(0x0F, 0x8C08);
}

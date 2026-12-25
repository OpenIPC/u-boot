/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define BIST_POLL	(5 * TICKS_1US)
#define BIST_TRIES	30000
#define BIST_DONE	0x8000
#define BIST_FAILED	0x4000
/* U-Boot and Linux keep data at the end of DRAM over a reboot */
#define BIST_SPARED	0x300000u

struct ddr_type {
	const char *name;
	uint32_t synth;
	uint16_t dig[11];
	uint16_t dig_14;
	uint16_t timing[11];
	uint16_t dig2_40;
	uint16_t ana_02, ana_07, ana_1e, ana_1f, ana_2a, ana_5c;
	uint8_t ddr2;
};

struct ddr_board {
	uint8_t bond;
	const struct ddr_type *type;
	uint16_t dig_02, dig_04;
	uint16_t ana_05, wr_coarse, ana_1d, ana_25, ana_29;
	uint16_t rd_phase;
	uint16_t ana_3d, ana_3f, ana_49;
	uint16_t rd_lane, rd_bit[4];
	uint16_t wr_bit[2], wr_dqm;
	uint16_t mode;
	uint8_t plain_wake;
};

static const struct ddr_type ddr2_1333 = {
	.name = "DDR2 1333", .synth = 0x298000, .ddr2 = 1,
	.dig = { 0x0292, 0, 0x1B50, 0, 0x2777, 0x9598, 0x404C, 0x0003,
		 0x4004, 0x8000, 0xC000 },
	.dig_14 = 0x70,
	.timing = { 0x0909, 0x071E, 0x2707, 0x0908, 0x0905, 0x0304, 0x0528,
		    0x0046, 0xE000, 0x0000, 0x0900 },
	.dig2_40 = 0,
	.ana_02 = 0, .ana_07 = 0x8F, .ana_1e = 0x9111, .ana_1f = 0x1111,
	.ana_2a = 0x4000, .ana_5c = 0x1111,
};

static const struct ddr_type ddr3_2133 = {
	.name = "DDR3 2133", .synth = 0x1A67D7,
	.dig = { 0x03A3, 0, 0x1640, 0, 0x3287, 0xE80A, 0xC0AB, 0x1124,
		 0x4004, 0x8028, 0xC000 },
	.dig_14 = 0x50,
	.timing = { 0x0E0E, 0x0724, 0x3208, 0x100A, 0x0E08, 0x0604, 0x052A,
		    0x00AB, 0xE000, 0x0000, 0x0E00 },
	.dig2_40 = 0x40,
	.ana_02 = 0x80, .ana_07 = 0x8B, .ana_1e = 0x9511, .ana_1f = 0x9055,
	.ana_2a = 0xC000, .ana_5c = 0x5555,
};

#define DDR2_BOARD	.type = &ddr2_1333, .dig_04 = 0x1E99, .ana_3f = 0x2E, .ana_49 = 0x77
#define DDR3_BOARD	.type = &ddr3_2133, .ana_05 = 0x77, .ana_25 = 0x6060, \
			.ana_3d = 0x8, .ana_3f = 0x2E, .ana_49 = 0x77
#define DIG_04_QFN88	0x24EE
#define DIG_04_QFN128	DDR_SET(0x64E0, 0x24EE)

static const struct ddr_board boards[] = {
	{
		.bond = 0x00, DDR2_BOARD,
		.dig_02 = 0x52, .ana_05 = DDR_SET(0xAA, 0x1100),
		.wr_coarse = 0x2222, .ana_1d = 0x5050, .ana_25 = 0x5050,
		.ana_29 = 8, .rd_phase = 0x0404, .ana_3d = 0xC,
		.rd_lane = 0x0014, .rd_bit = { 0xC9EC, 0xCEEE, 0x3111, 0x6413 },
		.wr_bit = { 0x4444, 0x4444 }, .wr_dqm = 0x44, .mode = 0x3,
	}, {
		.bond = 0x04, DDR2_BOARD,
		.dig_02 = 0x52, .ana_05 = DDR_SET(0x77, 0x1100),
		.wr_coarse = 0x1111, .ana_1d = 0x7073,
		.ana_29 = 8, .rd_phase = 0x0404, .ana_3d = 0x7,
		.rd_lane = 0x1217, .rd_bit = { 0x2125, 0x3444, 0x1211, 0x4311 },
		.wr_bit = { 0x5555, 0x5555 }, .wr_dqm = 0x55, .mode = 0x3,
	}, {
		.bond = 0x10, .type = &ddr2_1333, .dig_04 = 0x1E99,
		.dig_02 = 0x51, .ana_05 = DDR_SET(0, 0x1100),
		.wr_coarse = 0x1122, .ana_1d = 0x7070,
		.ana_29 = 9, .rd_phase = 0x0404, .ana_3d = 0xC,
		.ana_3f = DDR_SET(0x2E, 0x20), .ana_49 = DDR_SET(0x77, 0),
		.rd_lane = 0x0113, .rd_bit = { 0x9DBB, 0xBBCA, 0x2312, 0x5430 },
		.wr_bit = { 0x4444, 0x4444 }, .wr_dqm = 0x44,
		.mode = DDR_SET(0xA, 0x2), .plain_wake = DDR_SET(1, 0),
	}, {
		.bond = 0x14, DDR2_BOARD,
		.dig_02 = 0x51, .ana_05 = DDR_SET(0, 0x1100),
		.wr_coarse = 0x1111, .ana_1d = 0x7070,
		.ana_29 = 7, .rd_phase = 0x0A0A, .ana_3d = 0xC,
		.rd_lane = 0x0003, .rd_bit = { 0x9DCB, 0xBDFA, 0x2312, 0x5430 },
		.wr_bit = { 0x5555, 0x5555 }, .wr_dqm = 0x44, .mode = 0x2,
	}, {
		.bond = 0x18, DDR2_BOARD,
		.dig_02 = 0x52, .ana_05 = DDR_SET(0, 0x1100),
		.wr_coarse = 0x1111, .ana_1d = 0x7070,
		.ana_29 = 7, .rd_phase = 0x0404, .ana_3d = 0xC,
		.rd_lane = 0x1317, .rd_bit = { 0x4564, 0x5674, 0x2233, 0x6631 },
		.wr_bit = { 0x5555, 0x5555 }, .wr_dqm = 0x55, .mode = 0x2,
	}, {
		.bond = 0x11, DDR3_BOARD,
		.dig_02 = 0xF, .dig_04 = DIG_04_QFN88,
		.wr_coarse = 0x1111, .ana_1d = 0x6067, .rd_phase = 0x0404,
		.rd_lane = 0x1311, .rd_bit = { 0x6760, 0x8685, 0x5444, 0x6675 },
		.wr_bit = { 0x5555, 0x5555 }, .wr_dqm = 0x55,
	}, {
		.bond = 0x15, DDR3_BOARD,
		.dig_02 = 0xE, .dig_04 = DIG_04_QFN88,
		.wr_coarse = 0x1111, .ana_1d = 0x6066, .rd_phase = 0x0A0A,
		.rd_lane = 0x1300, .rd_bit = { 0x6760, 0x8685, 0x5444, 0x6675 },
		.wr_bit = { 0x4444, 0x4444 }, .wr_dqm = 0x44,
	}, {
		.bond = 0x19, DDR3_BOARD,
		.dig_02 = 0xF, .dig_04 = DIG_04_QFN88,
		.wr_coarse = 0x1122, .ana_1d = 0x3038, .ana_29 = 2,
		.rd_phase = 0x0404,
		.rd_lane = 0x1212, .rd_bit = { 0x7571, 0xA7B8, 0x4545, 0x8899 },
		.wr_bit = { 0x4444, 0x4444 }, .wr_dqm = 0x44,
	}, {
		.bond = 0x21, DDR3_BOARD,
		.dig_02 = 0xE, .dig_04 = DIG_04_QFN128,
		.wr_coarse = 0x1111, .ana_1d = 0x6068, .ana_29 = 1,
		.rd_phase = 0x0404,
		.rd_lane = 0x1212, .rd_bit = { 0x5450, 0x7473, 0x4423, 0x6776 },
		.wr_bit = { 0x4444, 0x4444 }, .wr_dqm = 0x44,
	}, {
		.bond = 0x23, DDR3_BOARD,
		.dig_02 = DDR_SET(0xF, 0xE), .dig_04 = DIG_04_QFN128,
		.wr_coarse = 0x1111, .ana_1d = 0x6067, .rd_phase = 0x0404,
		.rd_lane = 0x1300, .rd_bit = { 0x6760, 0x8685, 0x5444, 0x6675 },
		.wr_bit = { 0x5555, 0x5555 }, .wr_dqm = 0x55,
	}, {
		.bond = 0x25, DDR3_BOARD,
		.dig_02 = 0xE, .dig_04 = DIG_04_QFN128,
		.wr_coarse = 0x1111, .ana_1d = 0x6065, .rd_phase = 0x0A0A,
		.rd_lane = 0x0003, .rd_bit = { 0x7783, 0x9696, 0x5554, 0x8676 },
		.wr_bit = { 0x4444, 0x5555 }, .wr_dqm = 0x54,
	}, {
		.bond = 0x29, DDR3_BOARD,
		.dig_02 = 0xE, .dig_04 = DIG_04_QFN128,
		.wr_coarse = 0x1122, .ana_1d = 0x4047, .ana_29 = 2,
		.rd_phase = 0x0404,
		.rd_lane = 0x1513, .rd_bit = { 0x7580, 0xB8A7, 0x3313, 0x5655 },
		.wr_bit = { 0x4444, 0x4444 }, .wr_dqm = 0x44,
	},
};

static const uint32_t group_bases[] = {
	REG(MIU_DIG, 0x20), REG(MIU_DIG, 0x30), REG(MIU_DIG, 0x40),
	REG(MIU_DIG, 0x50), REG(MIU_ANA2, 0x00), REG(MIU_ANA2, 0x10),
};

static void ana(unsigned int n, uint16_t v)
{
	w16(REG(MIU_ANA, n), v);
}

static void dig(unsigned int n, uint16_t v)
{
	w16(REG(MIU_DIG, n), v);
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
	w16(REG(MIU_ANA2, 0x73), extra);
}

static void fifo_reset(void)
{
	ana(0x0F, 0x5);
	ana(0x0F, 0xF);
	ana(0x0F, 0x5);
}

static void phy_power_up(const struct ddr_type *t)
{
	ana(0x3C, 1);
	ana(0x1B, 0x0400);
	ana(0x1A, 0x2004);
	ana(0x45, 1);
	ana(0x46, 0x0800);
	ana(0x18, t->synth);
	ana(0x19, t->synth >> 16);
	delay_ticks(TICKS_1MS);
	ana(0x11, 4);
	ana(0x16, 0x0114);
}

static void controller_timing(const struct ddr_board *b)
{
	const struct ddr_type *t = b->type;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(t->dig); i++)
		dig(1 + i, i == 1 ? b->dig_02 : i == 3 ? b->dig_04 : t->dig[i]);
	dig(0x14, t->dig_14);
	if (t->ddr2)
		dig(0x69, 0x6000);
	w16(REG(MIU_DIG2, 0x11), 3);
	if (t->ddr2)
		w16(REG(MIU_DIG2, 0x1F), 0);
	for (i = 0; i < ARRAY_SIZE(t->timing); i++)
		w16(REG(MIU_DIG2, 0x20 + i), t->timing[i]);
	w16(REG(MIU_DIG2, 0x40), t->dig2_40);
	w16(REG(MIU_DIG2, 0x43), 0);
	w16(REG(MIU_DIG2, 0x7F), 0);
	for (i = 0; i < 3; i++)
		w16(REG(MIU_ANA2, 0x30 + i), 0);
	w16(REG(MIU_ANA2, 0x33), 0x30);
	w16(REG(MIU_ANA2, 0x34), 0x5000);
}

static void phy_setup(const struct ddr_board *b)
{
	const struct ddr_type *t = b->type;

	ana(0x01, 0xAAAA);
	ana(0x02, t->ana_02);
	ana(0x05, b->ana_05);
	ana(0x07, t->ana_07);
	ana(0x17, b->wr_coarse);
	ana(0x1C, 0x77);
	ana(0x1D, b->ana_1d);
	ana(0x1E, t->ana_1e);
	ana(0x1F, t->ana_1f);
	ana(0x24, 0x77);
	ana(0x25, b->ana_25);
	ana(0x26, 0x11);
	ana(0x27, 0x11);
	ana(0x28, 0x1111);
	ana(0x29, b->ana_29);
	ana_fill(0x36, 2, 0x0808);
	ana_fill(0x3A, 2, b->rd_phase);
	ana(0x3D, b->ana_3d);
	ana(0x3F, b->ana_3f);
	ana(0x49, b->ana_49);
	ana(0x4A, b->rd_lane);
	ana(0x4B, 0);
	ana_seq(0x50, b->rd_bit, 4);
	ana_fill(0x54, 4, 0x1111);
	ana(0x5B, 0);
	ana(0x5C, t->ana_5c);
	ana_fill(0x5D, 3, t->ana_5c & 0x0FFF);
	ana_fill(0x68, 2, b->wr_bit[0]);
	ana_fill(0x6A, 2, b->wr_bit[1]);
	ana(0x6C, b->wr_dqm);
	ana_fill(0x70, 4, 0x5555);
	ana(0x74, 0x55);
	if (t->ddr2)
		ana(0x7F, 0xC0C0);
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

static void pads_enable(const struct ddr_board *b)
{
	ana(0x45, 1);
	ana(0x38, 0x0800);
	ana_fill(0x2C, 4, 0);
	ana(0x6F, 0x7575);
	ana(0x0D, 0x8000);
	ana(0x0E, 0x20);
	ana(0x04, 0x3F);
	fifo_reset();
	dig(0x0F, 0x8C01);
	dig(0x0F, 0x8C00);
	if (b->plain_wake) {
		ana(0x00, 8);
		ana(0x0C, 0x2000);
	} else {
		ana(0x00, 0x2010);
		ana(0x00, 0);
		ana(0x0C, 0);
	}
	ana(0x3E, 0);
	ana(0x2A, b->type->ana_2a);
	delay_ticks(TICKS_1US);
	fifo_reset();
	ana(0x00, b->mode);
}

static void dram_power_up(void)
{
	dig(0x00, 0x0);
	delay_ticks(2 * TICKS_100US);
	dig(0x00, 0x8);
	dig(0x00, 0xC);
	delay_ticks(TICKS_1MS / 2);
	dig(0x00, 0xE);
	delay_ticks(TICKS_1US);
	dig(0x00, 0xF);
	delay_ticks(5 * TICKS_1US);
	fifo_reset();
}

void dram_restart(void)
{
	print("DRAM restart\r\n");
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

const struct ddr_type *ddr_init(unsigned int bond)
{
	const struct ddr_board *b = boards;

	while (b->bond != bond)
		if (++b == boards + ARRAY_SIZE(boards))
			return 0;

	dig(0x0F, 0x0C00);
	dig(0x0F, 0x0C00);
	dig(0x0F, 0x0C00);
	dig(0x0F, 0x0C01);
	mask_all(0xFFFE, 0xFFFF, 0xFFFE);
	phy_power_up(b->type);
	controller_timing(b);
	phy_setup(b);
	dll_start();
	dig(0x16, 0x8021);
	dig(0x7E, 0x951A);
	groups_write(9, 0xFFFF);
	groups_write(0, 0x8015);
	pads_enable(b);
	dram_power_up();
	dig(0x23, 0x7FFE);
	w16(REG(MIU_ANA2, 0x73), 0xFFFA);
	dig(0x7F, 0xA0E1);
	dig(0x7F, 0x80E1);
	dig(0x78, 0);
	mask_all(0, 0, 0);
	dig(0x0F, 0x8C08);
	print("DDR:   ");
	print(b->type->name);
	print("\r\n");
	return b->type;
}

int is_ddr3(void)
{
	return (r16(REG(MIU_DIG, 0x01)) & 3) == 3;
}

void ddr_trim(void)
{
	if (efuse_bit(0x44, 8))
		rmw16(REG(MIU_ANA, 0x58), 0xFF00, efuse(0x44, 7, 0) << 8);
}

void ddr_misc(void)
{
	w16(REG(0x1608, 0x02), 0x0808);
	w16(REG(MIU_PA, 0x03), 2);
	w16(REG(MIU_PA, 0x31), 2);
	w16(REG(MIU_PA, 0x1F), 1);
	w16(REG(MIU_PA, 0x3F), 1);
}

void miupll_init(void)
{
	w8x2(REG(MIUPLL, 0x02), 0);
	w8x2(REG(MIUPLL, 0x03), 0x022D);
	w8x2(REG(MIUPLL, 0x04), 0x10);
	w8(REG(MIUPLL, 0x01) + 1, 0);
	delay_ticks(TICKS_250US);
	rmw8(REG(CLKGEN, 0x17), 0x10, 0);
	w8(REG(CLKGEN, 0x17), 8);
	rmw8(REG(CLKGEN, 0x17), 0, 0x10);
	w8(REG(CLKGEN, 0x20), 4);
	w8(REG(L3BRIDGE, 0x01), 0x84);
	w8(REG(CLKGEN, 0x07), 0x10);
	delay_ticks(TICKS_250US);
}

uint32_t ddr_size(unsigned int bond)
{
	unsigned int code = 0;

	switch (bond & 3) {
	case 0: code = 6; break;
	case 1: code = 7; break;
	case 2:
	case 3: code = 8; break;
	}
	rmw16(REG(MIU_DIG, 0x69), 0xF000, 0xA000);
	rmw16(REG(MIU_DIG, 0x69), 0xF000, code << 12);
	return 0x100000u << code;
}

int ddr_bist(uint32_t size)
{
	uint32_t last = size - BIST_SPARED - 1;
	unsigned int i;
	uint16_t v;

	dig(0x70, 2);
	dig(0x7F, 0x80E1);
	dig(0x74, 0x5AA5);
	dig(0x71, 0);
	rmw16(REG(MIU_DIG, 0x6F), 0x000C, 0);
	dig(0x72, last >> 4);
	dig(0x73, last >> 20);
	dig(0x70, 3);
	for (i = 0; i <= BIST_TRIES; i++) {
		delay_ticks(BIST_POLL);
		v = r16(REG(MIU_DIG, 0x70));
		if (v & BIST_DONE)
			return i == BIST_TRIES || v & BIST_FAILED ? -1 : 0;
	}
	return -1;
}

static const struct {
	uint8_t bank, reg;
	uint16_t val;
} arbiter[] = {
	{ 0x12, 0x20, 0x811D }, { 0x12, 0x21, 0x3010 }, { 0x12, 0x22, 0x0400 },
	{ 0x12, 0x24, 0xFFD9 }, { 0x12, 0x25, 0x3210 }, { 0x12, 0x26, 0x7654 },
	{ 0x12, 0x27, 0xBA98 }, { 0x12, 0x28, 0xFEDC }, { 0x12, 0x2E, 0x0000 },
	{ 0x12, 0x2A, 0xFFCD }, { 0x12, 0x2C, 0x3010 },
	{ 0x12, 0x30, 0x801D }, { 0x12, 0x31, 0x3010 }, { 0x12, 0x32, 0x0400 },
	{ 0x12, 0x34, 0xFFFF }, { 0x12, 0x35, 0x3210 }, { 0x12, 0x36, 0x7654 },
	{ 0x12, 0x37, 0xBA98 }, { 0x12, 0x38, 0xFEDC }, { 0x12, 0x3C, 0xCDE0 },
	{ 0x12, 0x3E, 0x0000 },
	{ 0x12, 0x40, 0x811D }, { 0x12, 0x41, 0x3010 }, { 0x12, 0x42, 0x0400 },
	{ 0x12, 0x44, 0xFFFF }, { 0x12, 0x45, 0x3210 }, { 0x12, 0x46, 0x7654 },
	{ 0x12, 0x47, 0xBA98 }, { 0x12, 0x48, 0xFEDC }, { 0x12, 0x4A, 0xFF77 },
	{ 0x12, 0x4C, 0x01FF }, { 0x12, 0x4E, 0x0000 },
	{ 0x12, 0x50, 0x8015 }, { 0x12, 0x51, 0x2008 }, { 0x12, 0x52, 0x0400 },
	{ 0x12, 0x54, 0xFFFF }, { 0x12, 0x55, 0x3210 }, { 0x12, 0x56, 0x7654 },
	{ 0x12, 0x57, 0xBA98 }, { 0x12, 0x58, 0xFEDC }, { 0x12, 0x5C, 0xFFFF },
	{ 0x12, 0x5E, 0x0000 },
	{ 0x11, 0x70, 0x0002 }, { 0x11, 0x71, 0x001E }, { 0x11, 0x74, 0x0018 },
	{ 0x11, 0x75, 0x4008 }, { 0x11, 0x76, 0x0202 }, { 0x11, 0x7C, 0xFFCD },
	{ 0x12, 0x7F, 0x81C6 }, { 0x12, 0x29, 0x0000 },
};

void ddr_arbiter(void)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(arbiter); i++)
		w16(REG(0x1000 + arbiter[i].bank, arbiter[i].reg), arbiter[i].val);
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

struct ddr_type {
	const char *name;
	uint32_t synth;
	uint16_t dig[11];
	uint16_t dig_14;
	uint16_t timing[11];
	uint16_t dig2_40;
	uint16_t ana_02, ana_07, ana_1f, ana_25, ana_2a;
	uint8_t ddr2;
};

struct ddr_board {
	uint8_t bond;
	const struct ddr_type *type;
	uint16_t dig_02, dig_07;
	uint16_t ana_05, wr_coarse, ana_1d, ana_29;
	uint16_t rd_phase[2];
	uint16_t rd_lane, rd_bit[4];
	uint16_t wr_bit[4], wr_dqm;
	uint16_t drive;
	uint16_t ana_0d;
	uint16_t mode;
	uint8_t bga11, late_phase, late_wake;
};

static const struct ddr_type ddr2_200 = {
	.name = CFG_DDR_RATE == 1200 ? "DDR2 150MHz" : "DDR2 200MHz",
	.synth = CFG_DDR_RATE == 1200 ? 0x2E147B : 0x298000, .ddr2 = 1,
	.dig = { 0x0292, 0, 0x1B50, 0x1E99, 0x2777, 0x95A8, 0, 0x0203,
		 0x4004, 0x8000, 0xC000 },
	.dig_14 = 0x70,
	.timing = { 0x0909, 0x071E, 0x2707, 0x0908, 0x0905, 0x0304, 0x0528,
		    0x0046, 0xE000, 0x0000, 0x0900 },
	.dig2_40 = 0,
	.ana_02 = 0, .ana_07 = 0x8F, .ana_1f = 0x1111, .ana_25 = 0,
	.ana_2a = 0x4000,
};

#if CFG_DDR_RATE == 1866
#define DDR3_NAME	"DDR3 233MHz"
#define DDR3_SYNTH	0x1E8F5C
#define DDR3_DIG_03	0x1670
#elif CFG_DDR_RATE == 1600
#define DDR3_NAME	"DDR3 200MHz"
#define DDR3_SYNTH	0x228F5C
#define DDR3_DIG_03	0x1660
#elif CFG_DDR_RATE == 1200
#define DDR3_NAME	"DDR3 150MHz"
#define DDR3_SYNTH	0x2E147B
#define DDR3_DIG_03	0x1650
#elif CFG_DDR_RATE == 0
#define DDR3_NAME	"DDR3 266MHz"
#define DDR3_SYNTH	0x1A71DC
#define DDR3_DIG_03	0x1680
#else
#error CFG_DDR_RATE is 0, 1200, 1600 or 1866
#endif

static const struct ddr_type ddr3_266 = {
	.name = DDR3_NAME,
	.synth = DDR3_SYNTH,
	.dig = { 0x02A3, 0, DDR3_DIG_03, 0x24EE, 0x3287, 0xE80A, 0, 0x1124,
		 0x4004, 0x8028, 0xC000 },
	.dig_14 = 0x50,
	.timing = { 0x0E0E, 0x0724, 0x3208, 0x100A, 0x0E08, 0x0604, 0x052A,
		    0x00AB, 0xE000, 0x0000, 0x0E00 },
	.dig2_40 = 0x40,
	.ana_02 = 8, .ana_07 = 0x99, .ana_1f = 0x9011, .ana_25 = 0x6060,
	.ana_2a = 0xC000,
};

static const struct ddr_board boards[] = {
	{
		.bond = 0x00, .type = &ddr2_200,
		.dig_02 = REV(0x50, 0x53), .dig_07 = 0x404C,
		.wr_coarse = 0x1122, .ana_1d = REV(0x3030, 0x7064),
		.rd_phase = { REV(0x0606, 0) },
		.rd_lane = REV(0x0019, 0x131B),
		.rd_bit = { REV(0x2112, 0x0010), REV(0x2231, 0x0010),
			    REV(0x0212, 0x0112), REV(0x4220, 0x3211) },
		.wr_bit = { 0x4444, 0x4444, 0x4444, 0x4444 }, .wr_dqm = 0x44,
		.drive = 0x3333, .ana_0d = 0x8000, .mode = 0x9,
	}, {
		.bond = 0x01, .type = &ddr3_266,
		.dig_02 = 0x53, .dig_07 = 0xC076,
		.wr_coarse = 0x1111, .ana_1d = REV(0x6060, 0x6066),
		.rd_lane = 0x1612, .rd_bit = { 0x5550, 0x6564, 0x2220, 0x3232 },
		.wr_bit = { 0x4444, 0x4444, 0x5555, 0x5555 }, .wr_dqm = 0x54,
		.drive = REV(0x3333, 0x7777), .ana_0d = 0x8000, .mode = 0xA,
	}, {
		.bond = 0x04, .type = &ddr2_200,
		.dig_02 = 0x50, .dig_07 = 0x404C,
		.wr_coarse = 0x2222, .ana_1d = 0x6063, .ana_29 = 0xB,
		.rd_lane = 0x1618, .rd_bit = { 0x2121, 0x2222, 0x3220, 0x4420 },
		.wr_bit = { 0x4444, 0x4444, 0x4444, 0x4444 }, .wr_dqm = 0x44,
		.drive = 0x3333, .ana_0d = 0x8000, .mode = 0x9,
	}, {
		.bond = 0x05, .type = &ddr3_266,
		.dig_02 = 0x53, .dig_07 = 0xC0AB,
		.wr_coarse = 0x1122, .ana_1d = 0x6066,
		.rd_phase = { 0x0202, 0x0202 },
		.rd_lane = 0x1500, .rd_bit = { 0x6671, 0x8584, 0x2110, 0x3332 },
		.wr_bit = { 0x4444, 0x4444, 0x4444, 0x4444 }, .wr_dqm = 0x44,
		.drive = 0x3333, .ana_0d = 0x8000, .mode = 0xB,
	}, {
		.bond = 0x08, .type = &ddr3_266,
		.dig_02 = 0x53, .dig_07 = 0xC0AB,
		.wr_coarse = 0x1122, .ana_1d = 0x6060,
		.rd_phase = { 0x0202, 0x0202 },
		.rd_lane = 0x1201, .rd_bit = { 0x4460, 0x6464, 0x1010, 0x3332 },
		.wr_bit = { 0x4444, 0x4444, 0x4444, 0x4444 }, .wr_dqm = 0x44,
		.drive = 0x3333, .ana_0d = 0x8000, .mode = 0xC,
	}, {
		.bond = 0x09, .type = &ddr3_266,
		.dig_02 = 0x52, .dig_07 = 0xC076,
		.wr_coarse = 0x1111, .ana_1d = 0x6066,
		.rd_phase = { 0x0202 },
		.rd_lane = 0x1512, .rd_bit = { 0x4540, 0x5554, 0x2020, 0x2222 },
		.wr_bit = { 0x5555, 0x5555, 0x5555, 0x5555 }, .wr_dqm = 0x55,
		.drive = 0x7777, .ana_0d = 0x8000, .mode = 0xA,
	}, {
		.bond = 0x0B, .type = &ddr3_266,
		.dig_02 = 0x53, .dig_07 = 0xC0AB,
		.wr_coarse = 0x1121, .ana_1d = 0x6066,
		.rd_phase = { REV(0x0404, 0x0707) }, .late_phase = 1,
		.rd_lane = 0x1611, .rd_bit = { 0x5450, 0x5453, 0x1100, 0x3120 },
		.wr_bit = { 0x5555, 0x5555, 0x4444, 0x4444 }, .wr_dqm = 0x45,
		.drive = 0x7777, .ana_0d = REV(0x8222, 0x8000), .mode = 0xB,
	}, {
		.bond = 0x0D, .type = &ddr3_266,
		.dig_02 = 0x53, .dig_07 = 0xC0AB,
		.ana_05 = REV(0x1100, 0), .wr_coarse = 0x1122, .ana_1d = 0x6066,
		.rd_phase = { 0x0202, 0x0202 },
		.rd_lane = 0x1500, .rd_bit = { 0x6671, 0x8584, 0x2110, 0x3332 },
		.wr_bit = { 0x4444, 0x4444, 0x4444, 0x4444 }, .wr_dqm = 0x44,
		.drive = 0x3333, .ana_0d = 0x8000, .mode = 0xB,
	}, {
		.bond = 0x0F, .type = &ddr3_266,
		.dig_02 = 0x53, .dig_07 = 0xC0AB,
		.wr_coarse = 0x1122, .ana_1d = 0x6060,
		.rd_phase = { 0x0202, 0x0202 },
		.rd_lane = 0x1500, .rd_bit = { 0x6671, 0x8584, 0x2110, 0x3332 },
		.wr_bit = { 0x4434, 0x4444, 0x4444, 0x4444 }, .wr_dqm = 0x44,
		.drive = 0x3333, .ana_0d = 0x8000, .mode = 0xB,
	}, {
		.bond = 0x31, .type = &ddr3_266,
		.dig_02 = 0x53, .dig_07 = 0xC076,
		.wr_coarse = 0x1121, .ana_1d = REV(0x4020, 0x4026),
		.rd_phase = { 0x0202 },
		.rd_lane = 0x1102, .rd_bit = { 0x5450, 0x7463, 0x2020, 0x4343 },
		.wr_bit = { 0x5555, 0x5555, 0x4444, 0x4444 }, .wr_dqm = 0x45,
		.drive = 0x7777, .ana_0d = 0x8000, .mode = 0xC, .late_wake = 1,
	}, {
		.bond = 0x35, .type = &ddr3_266,
		.dig_02 = 0x52, .dig_07 = 0xC076,
		.wr_coarse = 0x1121, .ana_1d = 0x6066,
		.rd_phase = { 0x0202 },
		.rd_lane = 0x1300, .rd_bit = { 0x4340, 0x6564, 0x1010, 0x2121 },
		.wr_bit = { 0x5555, 0x5555, 0x4444, 0x4444 }, .wr_dqm = 0x45,
		.drive = 0x7777, .ana_0d = 0x8000, .mode = 0xC, .late_wake = 1,
	}, {
		.bond = 0x38, .type = &ddr3_266, .bga11 = 1, .late_wake = 1,
		.dig_02 = REV(0x52, 0x53), .dig_07 = 0xC118,
		.wr_coarse = 0x1111, .ana_1d = REV(0x6060, 0xA0A7), .ana_29 = REV(0, 9),
		.rd_phase = { REV(0x0406, 0x0404) },
		.rd_lane = 0x0102, .rd_bit = { 0x2001, 0x3311, 0x2021, REV(0x5354, 0x5334) },
		.wr_bit = { 0x4444, 0x4444, 0x5555, 0x5555 }, .wr_dqm = 0x54,
		.drive = REV(0x3333, 0x7777), .ana_0d = REV(0x8333, 0x8111),
		.mode = REV(0x5, 0xD),
	},
};

static const struct {
	uint8_t bond, same_as;
} aliases[] = {
	{ 0x0A, 0x05 }, { 0x0C, 0x08 }, { 0x2A, REV(0x0F, 0x05) },
	{ 0x2B, REV(0x0F, 0x0B) }, { 0x2F, 0x0F },
#if CFG_HW_REV
	{ 0x29, 0x09 }, { 0x2D, 0x05 },
#endif
};

#if CFG_HW_REV
static const uint16_t modes_a[] = {
	0x04CA, 0x0CA3, 0x08DC, 0x04CA, 0x0180, 0x0380, 0x1E83, 0x1E85,
	0x1E87, 0x10DF, 0x06CF, 0x189F, 0x07CF, 0x1E8F, 0x1E8F, 0x1E8F,
	0x1E8F, 0x1E88, 0x0380, 0x1E83, 0x1E8D, 0x1E8B, 0x1E8F, 0x1E8F,
	0x10EF, 0x06CF, 0x1E8F, 0x1E8F, 0x1E8F, 0x1E80, 0x1E80,
};

static const uint16_t modes_b[] = {
	0x04CA, 0x0CA3, 0x08DC, 0x04CA, 0x0180, 0x0380, 0x1E83, 0x1E83,
	0x1E8B, 0x1E8F, 0x1E8F, 0x07CF, 0x1E8F, 0x1E8F, 0x1E8F, 0x1E8C,
	0x0380, 0x1E83, 0x1E86, 0x1E8F, 0x0F8F, 0x1C9F, 0x1E8F, 0x1E8F,
	0x1E8F, 0x1E8C,
};
#endif

static const uint32_t group_bases[] = {
	REG(MIU_DIG, 0x20), REG(MIU_DIG, 0x30), REG(MIU_DIG, 0x40),
	REG(MIU_DIG, 0x50), REG(MIU_ANA2, 0x00), REG(MIU_ANA2, 0x10),
};

static const uint32_t client_bases[] = {
	REG(0x1650, 0x00), REG(0x1651, 0x00), REG(0x1652, 0x00),
	REG(0x1650, 0x30), REG(0x1651, 0x30), REG(0x1652, 0x30),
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
	unsigned int i;

	for (i = 0; i < count; i++)
		ana(first + i, v[i]);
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

static const struct ddr_board *find_board(unsigned int bond)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(aliases); i++)
		if (aliases[i].bond == bond)
			bond = aliases[i].same_as;
	for (i = 0; i < ARRAY_SIZE(boards); i++)
		if (boards[i].bond == bond)
			return &boards[i];
	return 0;
}

static void phy_power_up(const struct ddr_type *t)
{
	ana(0x3C, 1);
	if (!CFG_HW_REV) {
		delay_ticks(TICKS_1MS);
		ana(0x12, 0x1000);
		delay_ticks(TICKS_1MS);
		ana(0x12, 0);
		delay_ticks(TICKS_1MS);
	}
	ana(0x1B, 0x0400);
	ana(0x1A, 0x2004);
	ana(0x45, 1);
	ana(0x18, t->synth);
	ana(0x19, t->synth >> 16);
	if (CFG_DDR_SPREAD) {
		ana(0x15, t->ddr2 ? 0x0339 : 0x0528);
		ana(0x14, t->ddr2 ? 0xC032 : 0xC014);
	}
	delay_ticks(REV(TICKS_1MS, TICKS_100US));
	ana(0x11, 4);
	ana(0x16, 0x0114);
	ana(0x44, 0x11);
	w16(REG(0x1642, 0x00), 3);
}

static void controller_timing(const struct ddr_board *b)
{
	const struct ddr_type *t = b->type;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(t->dig); i++) {
		uint16_t v = t->dig[i];

		if (i == 1)
			v = b->dig_02;
		else if (i == 6)
			v = b->dig_07;
		dig(1 + i, v);
	}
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
	ana(0x1E, 0x9111);
	ana(0x1F, t->ana_1f);
	ana(0x24, 0x77);
	ana(0x25, t->ana_25);
	ana(0x26, 0x11);
	ana(0x27, 0x11);
	ana(0x28, CFG_HW_REV && b->bga11 ? 0x1110 : 0x1111);
	ana(0x29, b->ana_29);
	ana(0x36, 0x0808);
	ana(0x37, 0x0808);
	if (b->rd_phase[0] && !b->late_phase)
		ana(0x3A, b->rd_phase[0]);
	if (b->rd_phase[1])
		ana(0x3B, b->rd_phase[1]);
	ana(0x4A, b->rd_lane);
	ana_seq(0x50, b->rd_bit, 4);
	ana_fill(0x54, 4, 0x1111);
	ana(0x5B, 0);
	ana(0x5C, 0x1111);
	ana_fill(0x5D, 3, 0x0111);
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

static void clients_wake(void)
{
	unsigned int i;

	dig(0x0F, 0x8C01);
	for (i = 0; i < 3; i++)
		w16(REG(0x1650 + i, 0x59), 0xE000);
	w16(REG(0x1658, 0x70), 0);
	for (i = 0; i < 3; i++)
		w16(REG(0x1650 + i, 0x59), 0xE001);
	w16(REG(0x1658, 0x70), 1);
	dig(0x0F, 0x8C00);
}

static void pads_enable(const struct ddr_board *b)
{
	ana(0x45, 1);
	if (b->late_phase)
		ana(0x3A, b->rd_phase[0]);
	ana(0x38, 0x0800);
	ana(0x2C, b->drive & 0x0F0F);
	ana_fill(0x2D, 3, b->drive);
	ana(0x0D, b->ana_0d);
	ana(0x0E, 0x20);
	ana(0x04, 0x3F);
	fifo_reset();
	dig(0x0F, 0x8C01);
	dig(0x0F, 0x8C00);
	if (CFG_HW_REV && (CFG_HW_REV > 1 || !b->late_wake))
		clients_wake();
	if (!CFG_HW_REV && b->bga11) {
		ana(0x00, 0x2010);
		ana(0x00, 0);
		ana(0x0C, 0);
	} else {
		ana(0x00, 8);
		ana(0x0C, 0x2000);
	}
	ana(0x3E, 0);
	ana(0x2A, b->type->ana_2a);
	fifo_reset();
	ana(0x00, b->mode);
}

static void dram_power_up(const struct ddr_board *b)
{
	dig(0x00, 0x0);
	delay_ticks(REV(TICKS_1MS, 2 * TICKS_100US));
	dig(0x00, 0x8);
	dig(0x00, 0xC);
	delay_ticks(REV(TICKS_1MS, TICKS_1MS / 2));
	dig(0x00, 0xE);
	delay_ticks(REV(TICKS_1MS, TICKS_1US));
	dig(0x00, b->bga11 ? 0x1F : 0x0F);
	if (!CFG_HW_REV) {
		delay_ticks(TICKS_1MS);
		delay_ticks(TICKS_1MS);
	}
	delay_ticks(REV(TICKS_1MS, TICKS_100US));
	fifo_reset();
}

#if CFG_HW_REV
void ddr_restart(void)
{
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

static void modes_send(const uint16_t *m, unsigned int count, uint32_t settle)
{
	uint32_t strobe = REG(MIU_DIG, 0x00) + 1;

	rmw16(REG(MIU_DIG, 0x00), 0, 0x20);
	delay_ticks(settle);
	while (count--) {
		dig(0x0C, *m++);
		rmw8(strobe, 0x1E, 0);
		rmw8(strobe, 1, 0);
		rmw8(strobe, 0, 1);
		rmw8(strobe, 1, 0);
	}
	delay_ticks(settle);
	rmw16(REG(MIU_DIG, 0x00), 0x20, 0);
	delay_ticks(settle);
}

static void dram_modes(const struct ddr_board *b)
{
	if (b->bond == 0x0B)
		modes_send(modes_a, ARRAY_SIZE(modes_a), TICKS_1US);
	else if (CFG_HW_REV >= 3 && (b->bond == 0x01 || b->bond == 0x09))
		modes_send(modes_b, ARRAY_SIZE(modes_b), TICKS_1MS);
}
#endif

static void clients_open(void)
{
	unsigned int i;

	dig(0x23, 0x7FFE);
	w16(REG(MIU_ANA2, 0x73), 0xFFFA);
	dig(0x7F, 0xA0E1);
	dig(0x7F, 0x80E1);
	dig(0x78, 0);
	w16(REG(0x1658, 0x7F), 4);
	for (i = 0; i < 3; i++)
		w16(REG(0x1650 + i, 0x7F), 4);
	for (i = 0; i < ARRAY_SIZE(client_bases); i++)
		w16(client_bases[i] + (0x14 << 2), 0);
	for (i = 0; i < ARRAY_SIZE(client_bases); i++)
		w16(client_bases[i] + (0x13 << 2), 0x17);
	w16(REG(MIU_ANA2, 0x71), 0xFFFF);
	mask_all(0, 0, 0);
	dig(0x0F, 0x8C08);
	w16(REG(0x1610, 0x10), 2);
	w16(REG(0x1610, 0x30), 2);
	for (i = 0; i < 2; i++) {
		w16(REG(0x1610, 0x20 * i + 0), 0x0220);
		w16(REG(0x1610, 0x20 * i + 1), 0x0220);
		w16(REG(0x1610, 0x20 * i + 2), 0x0220);
		w16(REG(0x1610, 0x20 * i + 0x1F), 1);
	}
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

	for (i = 0; i < 5; i++, p++) {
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
	static const struct pad_code group_a[5] = {
		{ 0x2C, 8, 14 }, { 0x2F, 0, 8 }, { 0x2F, 4, 10 },
		{ 0x2F, 8, 12 }, { 0x2F, 12, 13 },
	};
	static const struct pad_code group_b[5] = {
		{ 0x2C, 0, 6 }, { 0x2E, 0, 0 }, { 0x2E, 4, 2 },
		{ 0x2E, 8, 4 }, { 0x2E, 12, 5 },
	};

	if (efuse(0x44, 6, 6))
		rmw16(REG(MIU_ANA, 0x58), 0x7E00, efuse(0x44, 5, 0) << 9);
	if (efuse(0x44, 10, 10))
		pads_adjust(group_a, efuse(0x44, 9, 7));
	if (efuse(0x44, 14, 14))
		pads_adjust(group_b, efuse(0x44, 13, 11));
}

const struct ddr_type *ddr_init(unsigned int bond)
{
	const struct ddr_board *b = find_board(bond);

	if (!b)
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
	dram_power_up(b);
	clients_open();
#if CFG_HW_REV
	dram_modes(b);
#endif
	ddr_efuse_trim();
	print("DDR:   ");
	print(b->type->name);
	print("\r\n");
	return b->type;
}

void miupll_init(void)
{
	static const struct {
		uint16_t mhz, setting;
	} pll[] = {
		{ 100, 0x022C }, { 133, 0x031C }, { 150, 0x031F },
		{ 166, 0x021C }, { 200, 0x0119 }, { 233, 0x011E },
		{ 266, 0x022C }, { 300, 0x022C }, { 333, 0x022C },
		{ 400, 0x0132 }, { 468, 0x0027 },
	};
	uint32_t synth = (r16(REG(MIU_ANA, 0x19)) & 0xFF) << 16 | r16(REG(MIU_ANA, 0x18));
	unsigned int i;

	if ((r16(REG(MIU_DIG, 0x01)) & 0xC) == 4)
		synth >>= 1;
	for (i = 0; i < ARRAY_SIZE(pll) - 1; i++)
		if (synth * pll[i].mhz >= 0x1B000000)
			break;
	w8x2(REG(MIUPLL, 2), 0);
	w8x2(REG(MIUPLL, 3), pll[i].setting);
	w8x2(REG(MIUPLL, 4), 0x10);
	w8(REG(MIUPLL, 1) + 1, 0);
	delay_ticks(TICKS_250US);
}

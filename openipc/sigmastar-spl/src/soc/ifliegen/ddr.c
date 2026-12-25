/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define BIST_DONE	0x0004
#define BIST_RESULT	0x0007
#define BIST_RUN	0x0F02
#define BIST_PATTERN	0x5AA5
#define BIST_MAX	0x40000000u
#define BIST_LIMIT	(5000 * TICKS_1MS)
#define SIZE_PROBE	16
#define SIZE_FIRST	5
#define SIZE_LAST	11

struct ddr_type {
	const char *name;
	uint16_t dig[11];
	uint16_t dig_14;
	uint16_t timing[11];
	uint16_t ana_02, ana_07, ana_17, ana_1e, ana_1f, ana_25, ana_26, ana_3d;
	uint16_t rx_term[4];
	uint16_t wr_bit, wr_dqm;
	uint16_t odt, odt_keep;
	uint8_t ddr2;
};

struct ddr_board {
	uint8_t bond;
	const struct ddr_type *type;
	uint32_t synth;
	uint16_t dig_02;
	uint16_t ana_05, ana_1d, ana_28;
	uint16_t rd_phase, rd_lane, rd_bit[4];
	uint8_t mode, again, reload;
};

static const struct ddr_type ddr2_1333 = {
	.name = "DDR2-1333", .ddr2 = 1,
	.dig = { 0x0292, 0, 0x1B50, 0x1E99, 0x2777, 0x9598, 0x404C, 0x0003,
		 0x4004, 0x8000, 0xC000 },
	.dig_14 = 0x70,
	.timing = { 0x0909, 0x071E, 0x2707, 0x0908, 0x0905, 0x0304, 0x0528,
		    0x0046, 0xE000, 0x0000, 0x0900 },
	.ana_02 = 0, .ana_07 = 0x8F, .ana_17 = 0x1122, .ana_1e = 0x9111,
	.ana_1f = 0x9111, .ana_25 = 0, .ana_26 = 0x11, .ana_3d = 0xC,
	.rx_term = { 0x1111, 0x0111, 0x0111, 0x0111 },
	.wr_bit = 0x4444, .wr_dqm = 0x44, .odt = 0x4000, .odt_keep = 0,
};

static const struct ddr_type ddr3_2133 = {
	.name = "DDR3-2133",
	.dig = { 0x02A3, 0, 0x1680, 0x64E0, 0x3287, 0xE8EA, 0xC0AB, 0x1F24,
		 0x4004, 0x8028, 0xC000 },
	.dig_14 = 0xB0,
	.timing = { 0x0E0E, 0x0724, 0x3208, 0x0E0A, 0x0E08, 0x0604, 0x052A,
		    0x00AB, 0xE000, 0x0000, 0x0E00 },
	.ana_02 = 8, .ana_07 = 0x99, .ana_17 = 0x1111, .ana_1e = 0x9222,
	.ana_1f = 0xA124, .ana_25 = 0x7070, .ana_26 = 0x44, .ana_3d = 0x8,
	.rx_term = { 0x4444, 0x0444, 0x0222, 0x0222 },
	.wr_bit = 0x5555, .wr_dqm = 0x55, .odt = 0xC000, .odt_keep = 0xFF00,
};

#define DDR2_BOARD	.type = &ddr2_1333, .dig_02 = 0x53, .mode = 0xA
#define DDR3_BOARD	.type = &ddr3_2133, .synth = 0x1A67D7

static const struct ddr_board boards[] = {
	{
		.bond = 0x00, DDR2_BOARD, .synth = 0x298000,
		.ana_1d = 0x4041, .ana_28 = 0x1112,
		.rd_phase = DDR_SET(0x0606, 0x0404), .rd_lane = DDR_SET(0x0214, 0x0213),
		.rd_bit = { DDR_SET(0x4455, 0x9A9B), DDR_SET(0x6575, 0xAACA),
			    DDR_SET(0x2111, 0x0101), DDR_SET(0x4210, 0x4220) },
	}, {
		.bond = 0x04, DDR2_BOARD, .synth = DDR_SET(0x298000, 0x228F5C),
		.again = DDR_SET(1, 0),
		.ana_1d = 0x4041, .ana_28 = 0x1113,
		.rd_phase = 0x0101, .rd_lane = 0x1212,
		.rd_bit = { 0x3354, 0x4565, 0x2211, 0x3310 },
	}, {
		.bond = 0x01, DDR3_BOARD, .dig_02 = 0x57, .reload = DDR_SET(1, 0),
		.ana_05 = 0x2200, .ana_1d = 0x7060, .ana_28 = 0x1112,
		.rd_phase = 0x0606, .rd_lane = DDR_SET(0x1201, 0x1301),
		.rd_bit = { DDR_SET(0x3220, 0x5550), DDR_SET(0x5352, 0x7474),
			    0x2110, DDR_SET(0x3232, 0x4432) },
	}, {
		.bond = 0x05, DDR3_BOARD, .dig_02 = 0x57,
		.ana_05 = DDR_SET(0x11AA, 0x2200), .ana_1d = 0x7060, .ana_28 = 0x1112,
		.rd_phase = 0x0101, .rd_lane = 0x1301,
		.rd_bit = { 0x5550, 0x7474, 0x2110, 0x4432 },
	}, {
		.bond = 0x09, DDR3_BOARD, .dig_02 = DDR_SET(0x57, 0x56),
		.ana_05 = 0x2200, .ana_1d = 0x6047, .ana_28 = 0x1112,
		.rd_phase = DDR_SET(0x0808, 0x0606), .rd_lane = 0x1411,
		.rd_bit = { 0x3340, 0x5352, 0x1110, 0x3332 },
	}, {
		.bond = 0x0A, DDR3_BOARD, .dig_02 = 0x57, .mode = 1,
		.ana_05 = 0x2200, .ana_1d = 0x6047, .ana_28 = 0x1112,
		.rd_phase = DDR_SET(0x0808, 0x0707), .rd_lane = DDR_SET(0x1411, 0x1311),
		.rd_bit = { DDR_SET(0x3340, 0x4041), DDR_SET(0x5352, 0x3553),
			    DDR_SET(0x1110, 0x2110), DDR_SET(0x3332, 0x3342) },
	}, {
		.bond = 0x0D, DDR3_BOARD, .dig_02 = DDR_SET(0x57, 0x56),
		.ana_05 = 0x2200, .ana_1d = 0x6047, .ana_28 = 0x1112,
		.rd_phase = DDR_SET(0x0202, 0x0101), .rd_lane = 0x1512,
		.rd_bit = { 0x3440, 0x4252, 0x2110, 0x2222 },
	}, {
		.bond = 0x0E, DDR3_BOARD, .dig_02 = DDR_SET(0x57, 0x56),
		.ana_05 = 0x2200, .ana_1d = 0x6047, .ana_28 = 0x1112,
		.rd_phase = 0x0202, .rd_lane = DDR_SET(0x1512, 0x1411),
		.rd_bit = { DDR_SET(0x3440, 0x3340), DDR_SET(0x4252, 0x5352),
			    DDR_SET(0x2110, 0x1110), DDR_SET(0x2222, 0x3332) },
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

static void phy_power_up(uint32_t synth)
{
	ana(0x3C, 1);
	ana(0x1B, 0x0400);
	ana(0x1A, 0x2004);
	ana(0x45, 1);
	ana(0x46, 0x0800);
	ana(0x18, synth);
	ana(0x19, synth >> 16);
	delay_ticks(TICKS_1MS);
	ana(0x11, 4);
	ana(0x16, 0x0114);
}

static void controller_timing(const struct ddr_board *b, int resume)
{
	const struct ddr_type *t = b->type;
	unsigned int i;

	dig(0x01, t->dig[0] | (resume ? 0xF000 : 0));
	for (i = 1; i < ARRAY_SIZE(t->dig); i++)
		dig(1 + i, i == 1 ? b->dig_02 : t->dig[i]);
	dig(0x14, t->dig_14);
	if (t->ddr2)
		dig(0x69, 0x6000);
	w16(REG(MIU_DIG2, 0x11), 3);
	if (t->ddr2)
		w16(REG(MIU_DIG2, 0x1F), 0);
	for (i = 0; i < ARRAY_SIZE(t->timing); i++)
		w16(REG(MIU_DIG2, 0x20 + i), t->timing[i]);
	w16(REG(MIU_DIG2, 0x40), 0);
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
	ana(0x17, t->ana_17);
	ana(0x1C, 0x77);
	if (b->reload)
		ana(0x1B, 0x0400);
	ana(0x1D, b->ana_1d);
	ana(0x1E, t->ana_1e);
	ana(0x1F, t->ana_1f);
	ana(0x24, 0x77);
	ana(0x25, t->ana_25);
	ana_fill(0x26, 2, t->ana_26);
	ana(0x28, b->ana_28);
	ana(0x29, 0);
	ana_fill(0x36, 2, 0x0808);
	ana_fill(0x3A, 2, b->rd_phase);
	ana(0x3D, t->ana_3d);
	ana(0x3F, 0x2E);
	ana(0x49, 0x77);
	ana(0x4A, b->rd_lane);
	ana(0x4B, 0);
	ana_seq(0x50, b->rd_bit, 4);
	ana_fill(0x54, 4, 0x1111);
	ana(0x5B, 0);
	ana_seq(0x5C, t->rx_term, 4);
	ana_fill(0x68, 4, t->wr_bit);
	ana(0x6C, t->wr_dqm);
	ana_fill(0x70, 4, 0x5555);
	ana(0x74, 0x55);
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

static void pads_enable(const struct ddr_board *b, int resume)
{
	const struct ddr_type *t = b->type;

	ana(0x45, 1);
	ana(0x38, 0x0800);
	ana_fill(0x2C, 4, 0);
	ana(0x6F, 0x7575);
	ana(0x0D, 0x8000);
	ana(0x0E, 0x20);
	ana(0x04, resume ? 0 : 0x3F);
	fifo_reset();
	dig(0x0F, 0x8C01);
	dig(0x0F, 0x8C00);
	if (resume) {
		rmw8(REG(MIU_ANA, 0x00), 0, 0x08);
		rmw8(REG(MIU_ANA, 0x00), 0, 0x10);
		rmw8(REG(MIU_ANA, 0x00) + 1, 0, 0x60);
		rmw8(REG(MIU_ANA, 0x0C) + 1, 0x40, 0x20);
	} else if (t->ddr2) {
		ana(0x00, 8);
		ana(0x0C, 0x2000);
	} else {
		ana(0x00, 0x2010);
		ana(0x00, 0);
		ana(0x0C, 0);
	}
	ana(0x3E, resume ? t->odt_keep : 0);
	ana(0x2A, t->odt | (resume ? 0x70 : 0));
	delay_ticks(TICKS_1US);
	fifo_reset();
	ana(0x00, b->mode | (resume ? 0x6018 : 0));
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

static const uint16_t qos[] = { 0x1650, 0x1651, 0x1652 };

static void qos_write(unsigned int n, uint16_t v)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(qos); i++)
		w16(REG(qos[i], n), v);
}

void qos_levels(void)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(qos); i++) {
		w16(REG(qos[i], 0x13), 0x17);
		w16(REG(qos[i], 0x43), 0x17);
	}
}

void ddr_clients(int open)
{
	static const uint8_t ports[] = {
		0x00, 0x01, 0x02, 0x40, 0x42, 0x20, 0x21, 0x22, 0x23,
	};
	uint16_t v = open ? 0 : 0xFFFF;
	unsigned int i;

	w16(REG(MIU_ANA2, 0x71), ~v);
	qos_write(0x14, v);
	qos_write(0x44, v);
	qos_write(0x13, 0x17);
	qos_write(0x43, 0x17);
	mask_all(v, v, v);
	dig(0x0F, 0x8C08);
	w16(REG(0x1610, 0x10), 2);
	w16(REG(0x1610, 0x30), 2);
	w16(REG(0x1611, 0x00), 2);
	w16(REG(0x1611, 0x02), 8);
	for (i = 0; i < ARRAY_SIZE(ports); i++)
		w16(REG(0x1610, ports[i]), open ? 0x2A20 : 0x2B20);
	if (open)
		w16(REG(0x1611, 0x04), 0x40);
	w16(REG(0x1610, 0x1F), 1);
}

static void dram_command(uint8_t cmd)
{
	uint32_t hi = REG(MIU_DIG, 0x00) + 1;

	rmw8(hi, 0x1E, cmd);
	rmw8(hi, 1, 0);
	rmw8(hi, 0, 1);
	rmw8(hi, 1, 0);
}

/* a manual refresh and precharge, with the controller's own commands stopped */
static void manual_begin(void)
{
	dig(0x0C, 0x0400);
	rmw8(REG(MIU_DIG, 0x00), 0x30, 0x20);
	dram_command(4);
	dram_command(2);
}

static void manual_end(void)
{
	dram_command(2);
	rmw8(REG(MIU_DIG, 0x00), 0x30, 0);
	delay_ticks(TICKS_1US);
	rmw8(REG(MIU_DIG, 0x00), 0, 0x10);
}

static void dram_mode_again(void)
{
	dig(0x70, 0);
	manual_begin();
	dig(0x00, 0x202E);
	delay_ticks(TICKS_1US);
	rmw8(REG(MIU_DIG, 0x00) + 1, 0x20, 0);
	w16(REG(MIU_ANA2, 0x73), 0x00FE);
	manual_end();
	delay_ticks(TICKS_1US);
}

void dram_wake(void)
{
	uint32_t mode = REG(MIU_ANA, 0x00);

	manual_begin();
	delay_ticks(TICKS_1US);
	dig(0x00, 0x202E);
	delay_ticks(TICKS_1US);
	w16(REG(0x1647, 0x7F), 0);
	delay_ticks(10 * TICKS_1US);
	rmw8(mode, 0, 0x08);
	rmw8(mode, 0x10, 0);
	rmw8(mode + 1, 0x60, 0);
	w8(REG(MIU_ANA, 0x3E) + 1, 0);
	rmw8(REG(MIU_ANA, 0x0C) + 1, 0, 0x20);
	rmw8(REG(MIU_ANA, 0x0C) + 1, 0x60, 0x20);
	delay_ticks(TICKS_1US);
	rmw8(REG(MIU_DIG, 0x01) + 1, 0xF0, 0);
	rmw8(REG(MIU_ANA, 0x2A), 0x70, 0);
	rmw8(REG(MIU_ANA, 0x04), 0, 0x3F);
	fifo_reset();
	rmw8(REG(MIU_DIG, 0x00) + 1, 0x20, 0);
	w16(REG(MIU_ANA2, 0x73), 0x00FE);
	delay_ticks(TICKS_1US);
	manual_end();
	delay_ticks(5 * TICKS_1US);
}

const char *ddr_init(unsigned int bond, int resume)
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
	phy_power_up(b->synth);
	controller_timing(b, resume);
	phy_setup(b);
	dll_start();
	dig(0x16, 0x8021);
	dig(0x7E, 0x951A);
	groups_write(9, 0xFFFF);
	groups_write(0, 0x8015);
	pads_enable(b, resume);
	dram_power_up();
	if (b->again && !resume)
		dram_mode_again();
	ddr_clients(1);
	w16(REG(0x1651, 0x44), 0);
	w16(REG(0x1652, 0x44), 0);
	w16(REG(0x1650, 0x44), 0);
	w16(REG(0x1651, 0x14), 0);
	w16(REG(0x1652, 0x14), 0);
	w16(REG(0x1650, 0x14), 0);
	qos_levels();
	return b->type->name;
}

void ddr_misc(void)
{
	w16(REG(0x1608, 0x02), 0x0808);
	w16(REG(0x1610, 0x03), 6);
	w16(REG(0x1610, 0x31), 6);
	w16(REG(0x1610, 0x1F), 1);
	w16(REG(0x1610, 0x3F), 1);
}

void ddr_early(void)
{
	if (efuse_bit(0x44, 6))
		rmw16(REG(MIU_ANA, 0x58), 0x7E00, efuse(0x44, 5, 0) << 9);
}

static int strength(int32_t v, int delta)
{
	v += delta;
	return v > 31 ? 31 : v < 1 ? 1 : v;
}

/* driver strength from the fuses; the data lanes' fields are in both halves of the PHY */
static void lanes_trim(unsigned int shift, int delta)
{
	unsigned int n;

	for (n = 0x23; n < 0x2A; n++) {
		uint32_t reg = REG(MIU_ANA, n);
		uint16_t v = strength(r16(reg) >> shift & 0x1F, delta) << shift;

		rmw16(reg, 0x1F << shift, v);
		rmw16(REG(MIU_ANA_HI, n), 0x1F << shift, v);
	}
}

static void command_trim(uint16_t bank, unsigned int n, int delta)
{
	uint32_t lo = REG(bank, 0x0D), hi = REG(bank, 0x16);
	int v = (r16(lo) >> 4 * n & 0xF) | (r16(hi) >> (13 + n) & 1) << 4;

	v = strength(v, delta);
	rmw16(lo, 0xF << 4 * n, (v & 0xF) << 4 * n);
	rmw16(hi, 0x2000 << n, v >> 4 << (13 + n));
}

void ddr_trim(void)
{
	static const int8_t deltas[] = { 0, -2, -4, -6, 0, 2, 4, 6 };
	int up = efuse_bit(0x44, 10), down = efuse_bit(0x44, 14);
	int up_by = deltas[efuse(0x44, 9, 7)], down_by = deltas[efuse(0x44, 13, 11)];
	unsigned int from, n;

	if ((r16(REG(MIU_DIG, 0x01)) & 3) != 3)
		ddr_early();
	if (up)
		lanes_trim(8, up_by);
	if (down)
		lanes_trim(0, down_by);
	from = r16(REG(0x1647, 0x72)) >> 8 & 3;
	if (!(from == 0 && up) && !(from == 3 && down))
		return;
	for (n = 0; n < 3; n++) {
		command_trim(MIU_ANA, n, from ? down_by : up_by);
		command_trim(MIU_ANA_HI, n, from ? down_by : up_by);
	}
}

void miupll_init(void)
{
	w8x2(REG(MIUPLL, 0x02), 0x0100);
	w8x2(REG(MIUPLL, 0x03), 0x031C);
	w8x2(REG(MIUPLL, 0x04), 0x0010);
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

/* the self-test engine fills the range with 5AA55AA5 and reads it back */
static int bist_run(uint32_t at, uint32_t len)
{
	uint32_t start;
	uint16_t v;

	rmw16(REG(0x1650, 0x59), 0, 0xE001);
	w16(REG(BIST, 0x50), 0);
	w16(REG(BIST, 0x52), 0x18);
	w16(REG(BIST, 0x50), BIST_RUN);
	w16(REG(BIST, 0x57), at >> 10);
	w16(REG(BIST, 0x58), at >> 26);
	w16(REG(BIST, 0x54), len >> 4);
	w16(REG(BIST, 0x55), len >> 20);
	w16(REG(BIST, 0x56), BIST_PATTERN);
	rmw16(REG(BIST, 0x50), 0, 1);
	start = ticks();
	do {
		v = r16(REG(BIST, 0x59));
		if (ticks() - start > BIST_LIMIT)
			return -1;
	} while (!(v & BIST_DONE));
	if ((r16(REG(BIST, 0x59)) & BIST_RESULT) != BIST_DONE)
		return -1;
	w16(REG(BIST, 0x50), 0);
	rmw16(REG(0x1650, 0x59), 0, 0xC000);
	return 0;
}

uint32_t ddr_size(void)
{
	volatile uint32_t *first = (volatile uint32_t *)DRAM_BASE;
	unsigned int code;

	rmw16(REG(MIU_DIG, 0x69), 0xF000, 0xA000);
	rmw16(REG(DDR_SIZE, 0x0D), 0xF, 0);
	*first = 0x12345678;
	for (code = SIZE_FIRST; code <= SIZE_LAST; code++) {
		bist_run(0x100000u << code, SIZE_PROBE);
		if (*first == BIST_PATTERN * 0x10001u)
			break;
	}
	if (code > SIZE_LAST)
		return 0;
	rmw16(REG(MIU_DIG, 0x69), 0xF000, code << 12);
	rmw16(REG(DDR_SIZE, 0x0D), 0xF, code);
	return 0x100000u << code;
}

int ddr_bist(uint32_t size)
{
	return bist_run(0, size > BIST_MAX ? BIST_MAX : size);
}

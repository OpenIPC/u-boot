/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define BIST_CTRL	REG(MIU_DIG, 0x70)
#define BIST_START	0x0001
#define BIST_FAIL	0x6000
#define BIST_DONE	0x8000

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

static void fifo_reset(void)
{
	ana(0x0F, 0x5);
	ana(0x0F, 0xF);
	ana(0x0F, 0x5);
}

static void clients_mask(void)
{
	unsigned int i;

	dig(0x0F, 0x0C00);
	dig(0x0F, 0x0C00);
	dig(0x0F, 0x0C00);
	dig(0x0F, 0x0C01);
	w16(group_bases[0] + (3 << 2), 0xFFFE);
	for (i = 1; i < ARRAY_SIZE(group_bases); i++)
		w16(group_bases[i] + (3 << 2), 0xFFFF);
	w16(REG(MIU_ANA2, 0x73), 0xFFFE);
}

static void phy_power_up(const struct ddr_type *t)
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

	dig(0x01, t->dig_01);
	dig(0x02, b->dig_02);
	dig(0x03, b->dig_03);
	dig(0x04, t->dig_04);
	dig(0x05, t->dig_05);
	dig(0x06, b->dig_06);
	dig(0x07, b->dig_07);
	dig(0x08, b->dig_08);
	dig(0x09, 0x4004);
	dig(0x0A, t->dig_0a);
	dig(0x0B, 0xC000);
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
	unsigned int i;

	ana(0x01, 0xAAAA);
	ana(0x02, t->ana_02);
	ana(0x05, t->ana_05);
	ana(0x07, t->ana_07);
	ana(0x17, 0x1122);
	ana(0x1C, 0x77);
	ana(0x1D, b->ana_1d);
	ana(0x1E, t->ana_1e);
	ana(0x1F, t->ana_1f);
	ana(0x24, 0x77);
	ana(0x25, t->ana_25);
	ana(0x26, t->ana_26);
	ana(0x27, t->ana_27);
	ana(0x28, b->ana_28);
	ana(0x29, b->ana_29);
	ana(0x36, 0x0808);
	ana(0x37, 0x0808);
	if (b->rd_phase[0])
		ana(0x3A, b->rd_phase[0]);
	if (b->rd_phase[1])
		ana(0x3B, b->rd_phase[1]);
	ana(0x4A, b->rd_lane);
	for (i = 0; i < 4; i++)
		ana(0x50 + i, b->rd_bit[i]);
	ana_fill(0x54, 4, 0x1111);
	ana(0x5B, 0);
	ana(0x5C, t->ana_5c);
	ana_fill(0x5D, 3, t->ana_5c & 0x0FFF);
	ana_fill(0x68, 4, b->wr_bit * 0x0101);
	ana(0x6C, b->wr_bit);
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

static void pads_enable(const struct ddr_board *b)
{
	ana(0x45, 1);
	ana(0x38, 0x0800);
	ana(0x2C, b->type->drive & 0x0F0F);
	ana_fill(0x2D, 3, b->type->drive);
	ana(0x0D, 0x8000);
	ana(0x0E, 0x20);
	ana(0x04, 0x3F);
	fifo_reset();
	dig(0x0F, 0x8C01);
	dig(0x0F, 0x8C00);
	ana(0x00, 0x2010);
	ana(0x00, 0);
	ana(0x0C, 0);
	ana(0x3E, 0);
	ana(0x2A, b->type->ana_2a);
	fifo_reset();
	ana(0x00, b->mode);
}

static void dram_power_up(uint16_t start)
{
	dig(0x00, 0x0);
	delay_ticks(TICKS_1MS);
	dig(0x00, 0x8);
	dig(0x00, 0xC);
	delay_ticks(TICKS_1MS);
	dig(0x00, 0xE);
	delay_ticks(TICKS_1MS);
	dig(0x00, start);
	delay_ticks(TICKS_1MS);
	delay_ticks(TICKS_1MS);
	delay_ticks(TICKS_1MS);
	fifo_reset();
}

void ddr_init(const struct ddr_board *b)
{
	clients_mask();
	phy_power_up(b->type);
	controller_timing(b);
	phy_setup(b);
	dll_start();
	dig(0x16, 0x8021);
	dig(0x7E, 0x951A);
	groups_write(9, 0xFFFF);
	groups_write(0, 0x8015);
	pads_enable(b);
	dram_power_up(b->type->start);
	dig(0x23, 0x7FFE);
	w16(REG(MIU_ANA2, 0x73), 0xFFFA);
	dig(0x7F, 0xA0E1);
	dig(0x7F, 0x80E1);
	dig(0x78, 0);
	print("DDR:   ");
	print(b->type->name);
	print("\r\n");
}

static void code_step(uint32_t reg, unsigned int shift, int delta)
{
	int v = (r16(reg) >> shift & 0x1F) + delta;

	rmw16(reg, 0x1F << shift, (v < 0 ? 0 : v > 31 ? 31 : v) << shift);
}

static void codes_adjust(uint16_t fused, unsigned int first)
{
	static const int8_t deltas[8] = { 0, -1, -2, -3, 0, 1, 2, 3 };
	unsigned int i;

	if (!(fused & 0x8000))
		return;
	for (i = 0; i < 5; i++) {
		code_step(REG(0x1015, first + i), 0, deltas[fused >> 12 & 7]);
		code_step(REG(0x1015, first + i), 8, deltas[fused >> 12 & 7]);
	}
}

void ddr_efuse_trim(void)
{
	uint16_t v = r16(REG(EFUSE, 0x0B));

	if (v & 0x0800)
		rmw16(REG(MIU_ANA, 0x58), 0x7E00, (v >> 5 & 0x3F) << 9);
	codes_adjust(r16(REG(EFUSE, 0x09)), 0x55);
	codes_adjust(v, 0x50);
}

void miupll_init(uint32_t synth)
{
	static const struct {
		uint16_t mhz, setting;
	} pll[] = {
		{ 150, 0x031F }, { 169, 0x021C }, { 201, 0x0119 },
		{ 241, 0x011E }, { 0, 0x022C },
	};
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(pll) - 1; i++)
		if (synth * pll[i].mhz >= 0x1B000000)
			break;
	w8(REG(MIUPLL, 1) + 1, 0);
	w8x2(REG(MIUPLL, 2), 0);
	w8x2(REG(MIUPLL, 3), pll[i].setting);
	w8x2(REG(MIUPLL, 4), 0x10);
}

void ddr_open(void)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(group_bases); i++)
		if (i != 4)
			w16(group_bases[i] + (3 << 2), 0);
	w16(REG(MIU_ANA2, 0x73), 0);
	dig(0x0F, 0x8C08);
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
	const unsigned int last = ARRAY_SIZE(probe) - 1;
	unsigned int i;

	for (i = 0; i <= last; i++)
		*(volatile uint32_t *)(DRAM_BASE + probe[i].offset) = probe[i].tag;
	for (i = 0; i <= last; i++) {
		unsigned int n = !i || i == last ? i : last - i;
		uint32_t at = n == last ? 0 : probe[n].offset;

		if (*(volatile uint32_t *)(DRAM_BASE + at) != probe[n].tag)
			continue;
		rmw16(REG(MIU_DIG, 0x69), 0xF000, probe[n].code << 12);
		rmw16(REG(MIU_DIG, 0x6F), 0, 1);
		rmw16(REG(MIU_DIG, 0x6F), 1, 0);
		return probe[n].size;
	}
	return 0;
}

int ddr_bist(uint32_t size)
{
	uint32_t last = (size - 0x100000 - 1) >> 4;
	uint16_t v;

	w16(BIST_CTRL, 0);
	dig(0x71, 0);
	dig(0x72, last);
	dig(0x73, last >> 16);
	dig(0x74, 0x5AA5);
	dig(0x78, 0);
	w16(BIST_CTRL, BIST_START);
	do {
		v = r16(BIST_CTRL);
	} while (!(v & BIST_DONE));
	if (v & BIST_FAIL)
		return -1;
	dig(0x78, 0);
	w16(BIST_CTRL, 0);
	return 0;
}

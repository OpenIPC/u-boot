/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ddr.h"
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define PHY(n)		REG(DDR_PHY, n)
#define PHY2(n)		REG(DDR_PHY2, n)
#define POWER		REG(EMI, 0x00)
#define TEST(n)		REG(0x1668, n)
#define TEST_BUS	REG(0x1650, 0x59)

#define FILL_LIMIT	(10000 * TICKS_1MS)
#define FILL_PATTERN	0x5AA5
#define FILL_MAX	0x40000000u
#define PROBE		0x12345678u
#define GROW_FIRST	5
#define GROW_LAST	11

static const uint16_t banks[] = {
	0x1010, 0x1011, 0x1012, 0x1013, 0x1608, 0x1610, 0x1611, 0x1613, 0x1614, 0x1642,
	0x1647, 0x1648, 0x1649, 0x164A, 0x164B, 0x1650, 0x1651, 0x1652, 0x1658,
};

static const uint16_t quiet[] = {
	AT(0x1012, 0x0F, 1), 0x0C01, AT(0x1012, 0x23, 1), 0xFFFE, AT(0x1012, 0x33, 1), 0xFFFF,
	AT(0x1012, 0x43, 1), 0xFFFF, AT(0x1012, 0x53, 1), 0xFFFF, AT(0x1011, 0x03, 1), 0xFFFF,
	AT(0x1011, 0x13, 1), 0xFFFF, AT(0x1011, 0x73, 1), 0xFFFE, AT(0x1012, 0x01, 1), 0x02A3,
	AT(0x1647, 0x5A, 1), 0x803F, AT(0x1647, 0x3C, 1), 1, AT(0x1647, 0x12, 1), 0x1000,
	AT(0x1647, 0x12, 1), 0, AT(0x1647, 0x44, 1), 0,
	END
};

static const uint16_t dll[] = {
	AT(0x1647, 0x31, 2), 0x007F, 0xF000, AT(0x1647, 0x30, 1), 0x00CB, AT(0x1647, 0x30, 1),
		0x00CF, AT(0x1647, 0x30, 1), 0x00CB, AT(0x1647, 0x30, 1), 0x00C3,
	AT(0x1647, 0x30, 1), 0x00CB, AT(0x1647, 0x30, 1), 0x00C3, AT(0x1647, 0x30, 1), 0x00CB,
	AT(0x1648, 0x60, 1), 0x00C1, AT(0x1648, 0x60, 1), 0x00C3, AT(0x1648, 0x60, 1), 0x00C1,
	AT(0x1648, 0x60, 1), 0x00C3, AT(0x1648, 0x60, 1), 0x00C0, AT(0x1647, 0x30, 1), 0x00C2,
	END
};

static const uint16_t post_dll[] = {
	AT(0x1647, 0x4D, 1), 0, AT(0x1647, 0x48, 1), 0xF0F1, AT(0x1647, 0x38, 1), 0x0800,
	AT(0x1647, 0x38, 1), 0x0800, AT(0x1647, 0x2C, 4), 0, 0, 0, 0,
	END
};

static const uint16_t unmask[] = {
	AT(0x1012, 0x23, 1), 0, AT(0x1012, 0x33, 1), 0, AT(0x1012, 0x43, 1), 0,
	AT(0x1012, 0x53, 1), 0, AT(0x1011, 0x03, 1), 0, AT(0x1011, 0x13, 1), 0,
	AT(0x1011, 0x73, 1), 0, AT(0x1012, 0x0F, 1), 0x8C08,
	END
};

static const uint16_t masters[] = {
	AT(0x1610, 0x00, 3), 0x2A20, 0x2A20, 0x2A20, AT(0x1610, 0x42, 1), 0x2A20,
	AT(0x1610, 0x20, 3), 0x2A20, 0x2A20, 0x2A20, AT(0x1650, 0x14, 1), 0,
	AT(0x1651, 0x14, 1), 0, AT(0x1652, 0x14, 1), 0, AT(0x1650, 0x44, 1), 0,
	AT(0x1651, 0x44, 1), 0, AT(0x1652, 0x44, 1), 0, AT(0x1610, 0x1F, 1), 1,
	AT(0x1610, 0x3F, 1), 1, AT(0x1650, 0x13, 1), 0x0017, AT(0x1651, 0x13, 1), 0x0017,
	AT(0x1652, 0x13, 1), 0x0017, AT(0x1650, 0x43, 1), 0x0017, AT(0x1651, 0x43, 1), 0x0017,
	AT(0x1652, 0x43, 1), 0x0017, AT(0x1658, 0x61, 1), 1, AT(0x1658, 0x63, 1), 0x033F,
	AT(0x1608, 0x09, 1), 0,
	END
};

static const uint16_t *const lists[] = {
	[RUN_QUIET] = quiet, [RUN_DLL] = dll, [RUN_POST_DLL] = post_dll,
	[RUN_UNMASK] = unmask, [RUN_MASTERS] = masters,
};

#define WAKE_PIN	REG(0x103E, 0x08)

static int warm;

static uint32_t reg_of(uint16_t at)
{
	return REG(banks[at >> 11], at >> 4 & 0x7F);
}

static void board_write(const struct ddr_board *b, unsigned int what)
{
	unsigned int i;

	if (what == 2) {
		w16(PHY(0x00), b->drive);
		return;
	}
	for (i = 0; i < ARRAY_SIZE(b->wr); i++)
		w16(REG(DDR_PHASE, (what ? 0x1A : 0x00) + i), (what ? b->rd : b->wr)[i]);
}

static void play(const uint16_t *s, const struct ddr_board *b)
{
	unsigned int n;
	uint32_t a;

	for (;;) {
		uint16_t at = *s++;

		n = at & 15;
		if (n) {
			for (a = reg_of(at); n--; a += 4)
				w16(a, *s++);
			continue;
		}
		switch (at >> 11) {
		case OP_END:
			return;
		case OP_WAIT:
			delay_ticks(*s++ * TICKS_1US);
			break;
		case OP_RUN:
			play(lists[at >> 4 & 0x7F], b);
			break;
		case OP_BOARD:
			board_write(b, at >> 4 & 0x7F);
			break;
		case OP_BYTE:
			w8(reg_of(s[0]), s[1]);
			s += 2;
			break;
		case OP_COLD:
		case OP_WARM:
			if (CFG_RESUME && warm != (at >> 11 == OP_WARM))
				s += at >> 4 & 0x7F;
			break;
		case OP_SET:
			rmw8(reg_of(s[0]), 0, s[1]);
			s += 2;
			break;
		}
	}
}

static void impedance(void)
{
	if (efuse_bit(0x4A, 6))
		rmw16(PHY(0x58), 0x7E00, efuse(0x4A, 5, 0) << 9);
}

const char *ddr_init(unsigned int bond, int resume)
{
	const struct ddr_kind *k = ddr_kind(bond);

	if (!k)
		return 0;
	warm = resume;
	impedance();
	rmw16(POWER, 1, 0);
	play(k->stream, k->board);
	return k->name;
}

void ddr_misc(void)
{
	static const uint16_t seq[][3] = {
		{ 0x1608, 0x02, 0x0808 },
		{ 0x1610, 0x03, 2 }, { 0x1610, 0x31, 2 }, { 0x1610, 0x03, 6 }, { 0x1610, 0x31, 6 },
		{ 0x1610, 0x1F, 1 }, { 0x1610, 0x3F, 1 },
		{ 0x0054, 0x00, 0 }, { 0x11DF, 0x00, 0 }, { 0x0054, 0x00, 0x11 }, { 0x11DF, 0x00, 7 },
	};
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(seq); i++)
		w16(REG(seq[i][0], seq[i][1]), seq[i][2]);
}

static uint16_t clamp(int v)
{
	return v < 1 ? 1 : v > 31 ? 31 : v;
}

static int fused_step(unsigned int lo)
{
	static const int8_t steps[] = { 0, -2, -4, -6, 0, 2, 4, 6 };

	return steps[efuse(0x4A, lo + 2, lo)];
}

static void shift_codes(unsigned int at, int by)
{
	uint16_t v, mask = 0x1F << at;
	unsigned int n;

	for (n = 0x23; n < 0x2A; n++) {
		v = clamp((r16(PHY(n)) >> at & 0x1F) + by) << at;
		rmw16(PHY(n), mask, v);
		rmw16(PHY2(n), mask, v);
	}
}

/* a five-bit drive code: four bits in 0D, the top one in 16 */
static void shift_drive(uint32_t bank, unsigned int i, int by)
{
	uint32_t low = bank + (0x0D << 2), high = bank + (0x16 << 2);
	uint16_t v = (r16(low) >> 4 * i & 0xF) | (r16(high) >> (13 + i) & 1) << 4;

	v = clamp(v + by);
	rmw16(low, 0xF << 4 * i, (v & 0xF) << 4 * i);
	rmw16(high, 0x2000 << i, (v >> 4) << (13 + i));
}

void ddr_trim(void)
{
	int pull_up = efuse_bit(0x4A, 10), pull_down = efuse_bit(0x4A, 14), by;
	uint16_t mode;
	unsigned int i;

	if (r16(PHY(0x5A)) & 0x100 || !(r16(PHY(0x5B)) & 0x8000))
		impedance();
	if (pull_up)
		shift_codes(8, fused_step(7));
	if (pull_down)
		shift_codes(0, fused_step(11));
	mode = r16(PHY(0x72)) >> 8 & 3;
	if (mode == 0 && pull_up)
		by = fused_step(7);
	else if (mode == 3 && pull_down)
		by = fused_step(11);
	else
		return;
	for (i = 0; i < 3; i++) {
		shift_drive(PHY(0), i, by);
		shift_drive(PHY2(0), i, by);
	}
}

/* the slowest MIU clock that keeps up with DRAM */
static int waking(void)
{
	if ((r16(REG(PM_RTC, 0x42)) & 0xFFF0) == 0xCBA0)
		return 1;
	rmw16(WAKE_PIN, 0x000E, 0x000C);
	return r16(WAKE_PIN) & 1;
}

void miupll_init(void)
{
	static const struct {
		uint16_t mhz;
		uint8_t mul, div;
	} rates[] = {
		{ 100, 0x15, 3 }, { 133, 0x1C, 3 }, { 150, 0x1F, 3 }, { 166, 0x1C, 2 },
		{ 200, 0x19, 1 }, { 216, 0x1B, 1 }, { 233, 0x1E, 1 }, { 266, 0x2D, 2 },
		{ 300, 0x32, 2 }, { 333, 0x2A, 1 }, { 400, 0x32, 1 }, { 432, 0x24, 0 },
		{ 466, 0x24, 0 }, { 533, 0x24, 0 },
	};
	uint32_t synth = r16(PHY(0x18)) | (uint32_t)r16(PHY(0x19)) << 16;
	uint16_t v = r16(PHY(0x1A)), least = 0;
	uint32_t want = ((v & 0x7F) >> 2 ? (v & 0x7F) >> 2 : 1) << (v & 3);
	unsigned int i;

	if (CFG_AOV && !waking())
		least = 300;
	for (i = 0; want * 0x1B00000 - synth > rates[i].mhz * synth || rates[i].mhz < least;)
		if (++i == ARRAY_SIZE(rates))
			halt("DRAM clock");
	w8x2(REG(MIUPLL, 0x02), 0);
	w8(REG(MIUPLL, 0x03), rates[i].mul);
	w8(REG(MIUPLL, 0x03) + 1, rates[i].div);
	w8x2(REG(MIUPLL, 0x04), 0x0010);
	w8(REG(MIUPLL, 0x01) + 1, 0);
	delay_ticks(TICKS_250US);
	rmw8(REG(CLKGEN, 0x17), 0x10, 0);
	w8(REG(CLKGEN, 0x17), 0x08);
	rmw8(REG(CLKGEN, 0x17), 0, 0x10);
	w8(REG(CLKGEN, 0x20), 4);
	w8(REG(L3BRIDGE, 0x01), 0x84);
	w8(REG(CLKGEN, 0x07), 0x10);
	delay_ticks(TICKS_250US);
}

int ddr_fill(uint32_t at, uint32_t len)
{
	rmw16(TEST(0x50), 1, 0);
	rmw16(TEST(0x59), 0, 8);
	rmw16(TEST_BUS, 0, 0xC000);
	w16(TEST(0x50), 0);
	w16(TEST(0x52), 0x18);
	w16(TEST(0x50), 0x0F02);
	w16(TEST(0x57), at >> 10);
	w16(TEST(0x58), at >> 26);
	w16(TEST(0x54), len >> 4);
	w16(TEST(0x55), len >> 20);
	w16(TEST(0x56), FILL_PATTERN);
	rmw16(TEST(0x50), 1, 1);
	if (wait_bit(TEST(0x59), 4, FILL_LIMIT) || (r16(TEST(0x59)) & 7) != 4)
		return -1;
	w16(TEST(0x50), 0);
	rmw16(TEST_BUS, 0xC000, 0);
	return 0;
}

void dram_restart(void)
{
	print("DRAM restart\r\n");
	w16(POWER, 0x0);
	delay_ticks(TICKS_1MS / 2);
	w16(POWER, 0x8);
	delay_ticks(TICKS_100US);
	w16(POWER, 0xC);
	delay_ticks(TICKS_1MS / 2);
	w16(POWER, 0xE);
	delay_ticks(TICKS_1MS / 2);
	w16(POWER, 0xF);
	delay_ticks(TICKS_1MS);
}

/* what is written past the end shows at the beginning */
static uint32_t size_probe(void)
{
	volatile uint32_t *first = (volatile uint32_t *)DRAM_BASE;
	unsigned int n;

	rmw16(REG(DDR_SIZE, 0x0D), 0xF, 0);
	*first = PROBE;
	for (n = GROW_FIRST; n <= GROW_LAST; n++) {
		ddr_fill(1u << (20 + n), 0x10);
		if (*first == (FILL_PATTERN << 16 | FILL_PATTERN)) {
			rmw16(REG(DDR_SIZE, 0x0D), 0xF, n);
			return 1u << (20 + n);
		}
	}
	return 0;
}

uint32_t ddr_size(void)
{
	uint32_t size = size_probe();

	if (!size) {
		dram_restart();
		size = size_probe();
	}
	return size;
}

int ddr_bist(uint32_t size)
{
	return ddr_fill(0, size < FILL_MAX ? size : FILL_MAX);
}

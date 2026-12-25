/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define ANA(n)		REG(MIU_ANA, n)
#define ANA2(n)		REG(MIU_ANA2, n)
#define DIG(n)		REG(MIU_DIG, n)
#define DIG2(n)		REG(MIU_DIG2, n)
#define DRIVE_MSB	ANA(0x6F)

#define NONE		0xFFFF

/* the columns of ddr_sets.h */
#define SET_1866	0
#define SET_1866_X8	1
#define SET_2133_X8	2
#define SET_1200_X8	3
#define SET_2133	4
#define SET_1200	5
#define SET_1066	6
#define SET_MCP_OLD	7
#define SET_MCP		8
#define SET_MCP_2133_6L	9
#define SET_MCP_2133	10
#define SET_MCP_6L	11
#define SET_MCP_2133_OLD 12

#if CFG_DDR_RATE == 2133
#define SET_BGA		(CFG_DDR_X8 ? SET_2133_X8 : SET_2133)
#elif CFG_DDR_RATE == 1200
#define SET_BGA		(CFG_DDR_X8 ? SET_1200_X8 : SET_1200)
#else
#define SET_BGA		(CFG_DDR_X8 ? SET_1866_X8 : SET_1866)
#endif
#if CFG_DDR_RATE == 2133 && !CFG_DDR_X8
#define SET_EXT		(CFG_DDR_BOARD == 1 ? SET_MCP_2133_6L : \
			 CFG_DDR_BOARD == 2 ? SET_MCP_2133_OLD : SET_MCP_2133)
#else
#define SET_EXT		(CFG_DDR_BOARD == 1 ? SET_MCP_6L : \
			 CFG_DDR_BOARD == 2 ? SET_MCP_OLD : SET_MCP)
#endif

enum { TYPE_BGA, TYPE_1866, TYPE_1066, TYPE_EXT, TYPES };

#define PICK(n, a, b, c, d, e, f, g, h, i, j, k, l, m) \
	((n) == 0 ? (a) : (n) == 1 ? (b) : (n) == 2 ? (c) : (n) == 3 ? (d) : \
	 (n) == 4 ? (e) : (n) == 5 ? (f) : (n) == 6 ? (g) : (n) == 7 ? (h) : \
	 (n) == 8 ? (i) : (n) == 9 ? (j) : (n) == 10 ? (k) : (n) == 11 ? (l) : (m))
#define COLUMNS(...) { PICK(SET_BGA, __VA_ARGS__), PICK(SET_1866, __VA_ARGS__), \
		       PICK(SET_1066, __VA_ARGS__), PICK(SET_EXT, __VA_ARGS__) }
#define SET(bank, reg, ...) { MIU_##bank - MIU_ANA, reg, COLUMNS(__VA_ARGS__) },
#define ALL(bank, reg, val) { MIU_##bank - MIU_ANA, reg, { val, val, val, val } },

static const struct {
	uint8_t bank, reg;
	uint16_t val[TYPES];
} setup[] = {
#include "ddr_sets.h"
};

#define SYNTH_1066	0x34DF56
#define SYNTH_1200	0x2E147B
#define SYNTH_1866	0x1E8F5C
#define SYNTH_2133	0x1A67D7
#define SYNTH_2133_MCP	0x19EC8F

#define EXT_2133	(SET_EXT == SET_MCP_2133 || SET_EXT == SET_MCP_2133_6L || \
			 SET_EXT == SET_MCP_2133_OLD)

static const struct ddr_type {
	const char *name;
	uint32_t synth;
	uint16_t clock, pads, drive;
	uint8_t reset, quick;
} types[TYPES] = {
	[TYPE_BGA] = {
		CFG_DDR_RATE == 2133 ? "DDR3-2133" : CFG_DDR_RATE == 1200 ? "DDR3-1200" : "DDR3-1866",
		CFG_DDR_RATE == 2133 ? SYNTH_2133 : CFG_DDR_RATE == 1200 ? SYNTH_1200 : SYNTH_1866,
		0xC000, 0x8000, SET_BGA == SET_1200 ? 0x0808 : 0x0A0A,
		CFG_DDR_RATE == 2133 ? 0x1F : 0x0F, SET_BGA == SET_1866,
	},
	[TYPE_1866] = { "DDR3-1866", SYNTH_1866, 0xC000, 0x8000, 0x0A0A, 0x0F, 1 },
	[TYPE_1066] = { "DDR2-1066", SYNTH_1066, 0x8000, 0x8000, 0x0A0A, 0x0F, 0 },
	[TYPE_EXT] = {
		EXT_2133 ? "external DDR3-2133" : "external DDR3-1866",
		SET_EXT == SET_MCP_2133 ? SYNTH_2133_MCP : EXT_2133 ? SYNTH_2133 : SYNTH_1866,
		0xC000, SET_EXT == SET_MCP_2133 ? 0x8111 : EXT_2133 ? 0x8333 : 0x8222,
		0x0A0A, 0x1F, 0,
	},
};

static const uint8_t dll_steps[] = { 0xCB, 0xCF, 0xCB, 0xC3, 0xCB, 0xC3, 0xCB, 0xC2, 0xC0 };

static const struct ddr_type *type;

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

static void power_up(const struct ddr_type *t)
{
	int quick = CFG_FAST_INIT && t->quick;

	w16(ANA(0x3C), 1);
	if (!quick)
		delay_ticks(TICKS_1MS);
	w16(ANA(0x12), 0x1000);
	if (!quick)
		delay_ticks(TICKS_1MS);
	w16(ANA(0x12), 0);
	if (!quick)
		delay_ticks(TICKS_1MS);
	w16(ANA(0x1B), 0x0400);
	w16(ANA(0x1A), 0x2004);
	w16(ANA(0x45), 0x0001);
	w16(ANA(0x18), t->synth);
	w16(ANA(0x19), t->synth >> 16);
	if (CFG_DDR_SPREAD && t != &types[TYPE_1066]) {
		w16(ANA(0x15), 0x046B);
		w16(ANA(0x14), 0xC01B);
	}
	delay_ticks(TICKS_1MS);
}

static void phy_init(const struct ddr_type *t, unsigned int mode)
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
	w16(ANA(0x2C), t->drive);
	for (i = 0x2D; i <= 0x2F; i++)
		w16(ANA(i), t->drive * 0x11);
	w16(ANA(0x0D), t->pads);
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
	w16(ANA(0x00), mode);
}

static void dram_start(const struct ddr_type *t)
{
	int quick = CFG_FAST_INIT && t->quick;

	w16(DIG(0x00), 0);
	delay_ticks(quick ? TICKS_1MS / 2 : TICKS_1MS);
	w16(DIG(0x00), 0x08);
	w16(DIG(0x00), 0x0C);
	if (quick) {
		delay_ticks(TICKS_1MS / 2);
		delay_ticks(TICKS_100US);
	} else {
		delay_ticks(TICKS_1MS);
	}
	w16(DIG(0x00), 0x0E);
	delay_ticks(TICKS_1MS);
	w16(DIG(0x00), t->reset);
	delay_ticks(TICKS_1MS);
	if (!quick) {
		delay_ticks(CFG_FAST_INIT ? TICKS_100US : TICKS_1MS);
		delay_ticks(CFG_FAST_INIT ? TICKS_100US : TICKS_1MS);
	}
	fifo_reset();
}

static void dram_restart(void)
{
	print("DRAM restarted\r\n");
	delay_ticks(TICKS_1MS);
	w16(DIG(0x00), 0);
	delay_ticks(TICKS_1MS / 2);
	w16(DIG(0x00), 0x08);
	delay_ticks(TICKS_100US);
	w16(DIG(0x00), 0x0C);
	delay_ticks(TICKS_1MS / 2);
	w16(DIG(0x00), 0x0E);
	delay_ticks(TICKS_1MS / 2);
	w16(DIG(0x00), type->reset);
	delay_ticks(TICKS_1MS);
}

int ddr_init(unsigned int bond)
{
	const struct ddr_type *t;
	unsigned int i, mode;

	switch (bond & 0x7F) {
	case 0x10:
	case 0x11:
		t = &types[TYPE_BGA];
		mode = bond & 1 ? 4 : 2;
		break;
	case 0x20:
	case 0x21:
		t = &types[TYPE_1866];
		mode = bond & 1 ? 4 : 2;
		break;
	case 0x22:
	case 0x23:
		t = &types[TYPE_1066];
		mode = 3;
		break;
	case PACKAGE_MCP:
		t = &types[TYPE_EXT];
		mode = 0;
		break;
	default:
		return -1;
	}
	type = t;
	print("DDR:   ");
	print(t->name);
	print("\r\n");

	if (SET_EXT == SET_MCP_2133_6L && t == &types[TYPE_EXT]) {
		w16(ANA(0x7E), 0);
		w16(ANA(0x7F), 0);
	}
	for (i = 0; i < 4; i++)
		w16(DIG(0x0F), 0x0C00 | (i == 3));
	clients(0xFFFE, 0xFFFF, 0xFFFE);
	power_up(t);
	for (i = 0; i < ARRAY_SIZE(setup); i++)
		if (setup[i].val[t - types] != NONE)
			w16(REG(MIU_ANA + setup[i].bank, setup[i].reg), setup[i].val[t - types]);
	phy_init(t, mode);
	dram_start(t);
	w16(DIG(0x23), 0x7FFE);
	w16(ANA2(0x73), 0xFFFA);
	w16(DIG(0x7F), 0xA0E1);
	w16(DIG(0x7F), 0x80E1);
	w16(DIG(0x78), 0);
	if (SET_BGA == SET_1200_X8 && t == &types[TYPE_BGA]) {
		w16(ANA(0x7E), 0xEFEF);
		w16(ANA(0x7F), 0xEFEF);
	}
	return 0;
}

struct drive {
	uint8_t reg, lo, msb;
};

static const struct drive drive_p[] = {
	{ 0x2C, 8, 14 }, { 0x2F, 0, 8 }, { 0x2F, 4, 10 }, { 0x2F, 8, 12 }, { 0x2F, 12, 13 },
	{ 0x2D, 8, 9 }, { 0x2D, 12, 11 },
};

static const struct drive drive_n[] = {
	{ 0x2C, 0, 6 }, { 0x2E, 0, 0 }, { 0x2E, 4, 2 }, { 0x2E, 8, 4 }, { 0x2E, 12, 5 },
	{ 0x2D, 0, 1 }, { 0x2D, 4, 3 },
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

static void drive_step(const struct drive *d, unsigned int step)
{
	static const int8_t steps[] = { 0, -2, -4, -6, 0, 2, 4, 6 };
	unsigned int i;
	int v;

	for (i = 0; i < ARRAY_SIZE(drive_p); i++, d++) {
		v = (r16(ANA(d->reg)) >> d->lo & 0xF) | (r16(DRIVE_MSB) >> d->msb & 1) << 4;
		v = step_code(v, steps[step]);
		rmw16(ANA(d->reg), 0xF << d->lo, (v & 0xF) << d->lo);
		rmw16(DRIVE_MSB, 1u << d->msb, (v >> 4) << d->msb);
	}
}

void ddr_trim(void)
{
	uint16_t zq = fuse(0x5B), drive = fuse(0x5C);

	if (zq & 0x8000)
		rmw16(ANA(0x58), 0x7E00, zq & 0x7E00);
	if (drive & 0x08)
		drive_step(drive_p, drive & 7);
	if (drive & 0x80)
		drive_step(drive_n, drive >> 4 & 7);
}

void miupll_init(unsigned int bond)
{
	static const struct {
		uint16_t mhz, setting;
	} pll[] = {
		{ 100, 0x0315 }, { 133, 0x031C }, { 150, 0x031F }, { 166, 0x021C },
		{ 200, 0x0119 }, { 233, 0x011E }, { 266, 0x022C }, { 300, 0x0232 },
		{ 333, 0x012A }, { 400, 0x0132 }, { 468, 0x0027 },
	};
	uint32_t synth = (r16(ANA(0x19)) & 0xFF) << 16 | r16(ANA(0x18));
	unsigned int i;

	if ((r16(DIG(0x01)) & 0xC) == 4)
		synth >>= 1;
	for (i = 0; i < ARRAY_SIZE(pll) - 2; i++)
		if (synth * pll[i].mhz >= 0x1B000000)
			break;
	if (CFG_MIU_468)
		i = ARRAY_SIZE(pll) - 1;
	else if ((bond & 0xFE) == 0x10)
		i = ARRAY_SIZE(pll) - 2;
	if (CFG_FAST_INIT == 2)
		w8(REG(MIUPLL, 0x01) + 1, 0);
	w8x2(REG(MIUPLL, 0x02), 0);
	w8x2(REG(MIUPLL, 0x03), pll[i].setting);
	w8x2(REG(MIUPLL, 0x04), 0x0010);
	if (CFG_FAST_INIT == 2)
		return;
	w8(REG(MIUPLL, 0x01) + 1, 0);
	delay_ticks(TICKS_250US);
}

void ddr_open(unsigned int bond)
{
	static const struct {
		uint8_t bank, reg;
		uint16_t val;
	} arbiter[] = {
		{ 2, 0x20, 0x801D }, { 2, 0x21, 0x1008 }, { 2, 0x30, 0x801D }, { 2, 0x31, 0x2010 },
		{ 2, 0x40, 0x801D }, { 2, 0x41, 0x2010 }, { 2, 0x50, 0x801D }, { 2, 0x51, 0x2010 },
		{ 1, 0x70, 0x0001 }, { 1, 0x71, 0x001E }, { 1, 0x75, 0x8008 }, { 1, 0x76, 0x0202 },
		{ 1, 0x7C, 0xFFCD }, { 2, 0x7F, 0x9000 },
	}, external[] = {
		{ CFG_HW_REV >= 3 ? 2 : 1, 0x2C, 0x1000 },
		{ 1, 0x70, 0x0002 }, { 1, 0x75, 0xA008 }, { 1, 0x76, 0x0402 },
		{ 1, 0x7C, 0xFE4D }, { 2, 0x0F, 0x8008 }, { 2, 0x20, 0x800D }, { 2, 0x21, 0x2010 },
		{ 2, 0x30, 0x800D }, { 2, 0x40, 0x800D }, { 2, 0x4D, 0x0000 }, { 3, 0x4F, 0x002C },
	};
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(arbiter); i++)
		w16(REG(MIU_ANA + arbiter[i].bank, arbiter[i].reg), arbiter[i].val);
	if ((bond & 0x7F) == PACKAGE_MCP)
		for (i = 0; i < ARRAY_SIZE(external); i++)
			w16(REG(MIU_ANA + external[i].bank, external[i].reg), external[i].val);
	for (i = 0x23; i <= 0x53; i += 0x10)
		w16(DIG(i), 0);
	w16(ANA2(0x13), 0);
	w16(ANA2(0x73), 0);
	w16(DIG(0x0F), 0x8C08);
	if ((r16(DIG(0x01)) & 0xC) != 4) {
		w16(ANA(0x03), 3);
		delay_ticks(10 * TICKS_1US);
		w16(ANA(0x3F), 8);
		w16(ANA(0x03), 0);
	}
}

static uint32_t size_look(void)
{
	static const struct {
		uint8_t at, tag, code;
		uint16_t mib;
	} probe[] = {
		{ 0, 0x11, 10, 1024 }, { 8, 0x88, 9, 512 }, { 4, 0x44, 8, 256 }, { 2, 0x22, 7, 128 },
		{ 1, 0x33, 6, 64 }, { 0, 0x99, 5, 32 },
	};
	static const uint8_t order[] = { 0, 4, 3, 2, 1, 5 };
	unsigned int i, at;

	for (i = 0; i < ARRAY_SIZE(order); i++) {
		at = order[i] == 5 ? 16 : probe[order[i]].at;
		*(volatile uint32_t *)(DRAM_BASE + (at << 25)) = probe[order[i]].tag * 0x01010101u;
	}
	for (i = 0; i < ARRAY_SIZE(probe); i++)
		if (*(volatile uint32_t *)(DRAM_BASE + ((uint32_t)probe[i].at << 25)) ==
		    probe[i].tag * 0x01010101u)
			break;
	if (CFG_FAST_INIT < 2 && CFG_HW_REV != 1 && i < ARRAY_SIZE(probe))
		rmw16(DIG(0x69), 0xF000, probe[i].code << 12);
	return i < ARRAY_SIZE(probe) ? (uint32_t)probe[i].mib << 20 : 0;
}

static void one_chip(void)
{
	static const struct {
		uint8_t reg;
		uint16_t val;
	} ana[] = {
		{ 0x4A, 0x1206 }, { 0x4B, 0x0403 }, { 0x50, 0xE2D8 }, { 0x51, 0x80B1 },
		{ 0x54, 0x8A08 }, { 0x55, 0x5657 }, { 0x68, 0x5444 },
	};
	unsigned int i;

	print("one DRAM chip\r\n");
	w16(DIG(0x01), 0x02A3);
	for (i = 0; i < ARRAY_SIZE(ana); i++)
		w16(ANA(ana[i].reg), ana[i].val);
	delay_ticks(TICKS_250US);
}

static uint32_t size_find(void)
{
	uint32_t size = size_look();

	if (!size && (package() & 0x7F) == PACKAGE_MCP && r16(DIG(0x01)) & 4) {
		one_chip();
		size = size_look();
	}
	if (CFG_FAST_INIT < 2) {
		rmw16(DIG(0x6F), 0, 1);
		rmw16(DIG(0x6F), 1, 0);
	}
	return size;
}

uint32_t ddr_size(void)
{
	uint32_t size = size_find();

	if (!size) {
		dram_restart();
		size = size_find();
	}
	return size;
}

static int bist_run(uint32_t size)
{
	uint32_t last = size - 0x100001;

	w16(DIG(0x70), 0);
	w16(DIG(0x71), 0);
	w16(DIG(0x72), last >> 4);
	w16(DIG(0x73), last >> 20);
	w16(DIG(0x74), 0x5AA5);
	w16(DIG(0x78), 0);
	w16(DIG(0x70), 1);
	while (!(r16(DIG(0x70)) & 0x8000))
		;
	return r16(DIG(0x70)) & 0x6000 ? -1 : 0;
}

int ddr_bist(uint32_t size)
{
	if (bist_run(size)) {
		dram_restart();
		if (bist_run(size))
			return -1;
	}
	w16(DIG(0x78), 0);
	w16(DIG(0x70), 0);
	return 0;
}

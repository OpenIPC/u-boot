/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "soc_priv.h"

static const struct pll {
	uint16_t bank;
	uint8_t on, mux, reset, source, channel;
	uint16_t want;
} plls[] = {
	[PLL_MAIN] = { 0x1030, 0x06, 0x0B, 0x11, 2, 2, 2000 },
	[PLL_CPU] = { CPUPLL, 0x1A, 0x1F, 0x25, 2, 0, 0x208D },
	[PLL_SYS] = { SYSPLL, 0x05, 0x0A, 0x16, 3, 3, 0x1046 },
	[PLL_USB0] = { 0x1420, 0x20, 0x25, 0x27, 3, 5, 2000 },
	[PLL_USB1] = { 0x141F, 0x20, 0x25, 0x27, 3, 6, 2000 },
	[PLL_MIU] = { MIUPLL, 0x05, 0x0A, 0x16, 2, 1, 7402 },
};

static uint16_t count(unsigned int source, unsigned int channel)
{
	count_start(source, channel);
	delay_ticks(600);
	w8(REG(CHIPTOP, 0x70) + 1, 0);
	delay_ticks(600);
	return r16(REG(CHIPTOP, 0x71));
}

void pll_retried(unsigned int id, unsigned int tries, uint16_t got)
{
	if (!tries)
		return;
	print("PLL ");
	print_hex(id, 1);
	print(" retries ");
	print_hex(tries, 2);
	print(", reads ");
	print_hex(got, 4);
	print("\r\n");
	if (tries == PLL_TRIES)
		halt("PLL");
	rmw16(REG(MAILBOX, 0x1D), 0, 1 << id);
}

void pll_check(unsigned int id)
{
	const struct pll *p = &plls[id];
	unsigned int tries;
	uint16_t got;

	w8(REG(CLKGEN, 0x74), 1);
	count(0x1A, 0);
	for (tries = 0;; tries++) {
		w8(REG(p->bank, p->on), 0x20);
		w8(REG(p->bank, p->mux), 0x63);
		got = count(p->source, p->channel);
		w8(REG(p->bank, p->on), 0);
		w8(REG(p->bank, p->mux), 0);
		if (got > p->want - p->want / 20 && got < p->want * 21 / 20)
			break;
		w8(REG(p->bank, p->reset), 0x3C);
		delay_ticks(120);
		w8(REG(p->bank, p->reset), 0xBC);
		delay_ticks(2400);
		if (tries == PLL_TRIES - 1) {
			tries++;
			break;
		}
	}
	pll_retried(id, tries, got);
}

void soc_clocks_init(void)
{
	static const uint16_t synths[] = {
		0x1201, 0x0001, 0x1001, 0x1678, 0x167F, 0x1681, 0x1670,
	};
	static const uint16_t gates[] = {
		0xFFFF, 0xFFFF, 0xFFFF, 0x820F, 0xFFF8, 0xEFFF, 0xFFFF, 0xFFFF,
		0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x277F,
		0x077F, 0x2000, 0xFFFF, 0x0017, 0x0000, 0xFFF0, 0xFFFF, 0xFFFF,
		0x0E0F, 0xFFFC, 0xFFFF, 0xFFFF,
	};
	static const uint16_t resets[] = { 0x1001, 0x1670, 0x1681, 0x1201, 0x167F, 0x1678 };
	unsigned int i;

	w8(REG(0x111B, 0x09), 0);
	w16(REG(MAILBOX, 0x1D), 0);
	w16(REG(MAILBOX, 0x1E), 0);
	pll_check(PLL_MAIN);
	post(0xB002);
	w8(REG(CLKGEN, 0x20), 4);
	rmw8(REG(CLKGEN, 0x17), 0x10, 0);
	w8(REG(CLKGEN, 0x17), 0x0C);
	w8(REG(CLKGEN, 0x17), 0x1C);
	for (i = 0; i < ARRAY_SIZE(synths); i++) {
		w8x2(REG(synths[i], 0x16), 0x0100);
		w8x2(REG(synths[i], 0x6A), 0x1022);
	}
	for (i = 0; i < ARRAY_SIZE(gates); i++)
		w8x2(REG(0x1001, 0x20 + i), gates[i]);
	w8(REG(CLKGEN, 0x01), 0x04);
	w8(REG(CLKGEN, 0x01), 0x24);
	w8(REG(PM_CLKGEN, 0x20), 0x80);
	for (i = 0; i < ARRAY_SIZE(resets); i++) {
		w8x2(REG(resets[i], 0x51), 0);
		w8(REG(resets[i], 0x52), 1);
	}
	w8(REG(L3BRIDGE, 0x3A) + 1, 0x80);

	w8(REG(CPUPLL, 0x62), 1);
	w8(REG(CPUPLL, 0x1F) + 1, 0x40);
	w8(REG(CPUPLL, 0x11) + 1, 0);
	delay_ticks(2400);
	pll_check(PLL_CPU);
	w16(REG(CPUPLL, 0x50), 0x0022);
	w16(REG(CPUPLL, 0x51), 0x8F5C);
	w8(REG(0x1020, 0x7C), 1);
	post(0xB012);
}

uint32_t soc_disabled(void)
{
	uint16_t v = r16(REG(CORNER, 0x19));
	unsigned int rule = v & 3, part = v >> 8 & 3, at;
	uint32_t blocks;

	if (rule == 1 || rule == 2)
		at = 0x1A;
	else if (rule == 3 && (part == 1 || part == 2))
		at = 0x1C;
	else
		return 0;
	blocks = r16(REG(CORNER, at)) | (uint32_t)r16(REG(CORNER, at + 1)) << 16;
	if (CFG_DISABLED_HALT && blocks & ~3u)
		halt("part with disabled blocks");
	return blocks;
}

void soc_disabled_off(uint32_t blocks)
{
	static const struct {
		uint8_t clock, unit;
		uint16_t pad, bank, first, last;
	} off[] = {
		{ 0x0A, 0x02, 0x0800, 0x1198, 0x0040, 0x0020 },
		{ 0x17, 0x08, 0x2000, 0x119A, 0x1000, 0x0800 },
	};
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(off); i++) {
		if (!(blocks >> i & 1))
			continue;
		rmw16(REG(CLKGEN2, off[i].clock), 1, 0);
		rmw16(REG(CHIPTOP, 0x1F), off[i].pad, 0);
		rmw16(REG(CHIPTOP, 0x6E), 0, off[i].first);
		rmw16(REG(off[i].bank, 0x21), 0, 1);
		rmw16(REG(0x1131, 0x12), 0, off[i].unit);
		rmw16(REG(0x1131, 0x14), 0, off[i].unit);
		delay_ticks(2);
		rmw16(REG(CHIPTOP, 0x6E), 0, off[i].last);
	}
}

void soc_publish_part(void)
{
	unsigned int copy = r16(REG(CORNER, 0x45)) >> 14;

	w16(REG(MAILBOX, 0x03), copy < 2 ? r16(REG(CORNER, copy ? 0x44 : 0x42)) & 0xFF : 0);
}

void soc_usb_plls(void)
{
	static const uint16_t banks[] = { 0x1420, 0x141F };
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(banks); i++) {
		w16(REG(banks[i], 0x22), 0x02C0);
		w8(REG(banks[i], 0x25) + 1, 0x40);
		w8(REG(banks[i], 0x27), 0xBC);
		w16(REG(banks[i], 0x20), 0x8F00);
		w16(REG(banks[i], 0x21), 0x022B);
		w16(REG(banks[i], 0x00), 0);
	}
	delay_ticks(2400);
	pll_check(PLL_USB0);
	pll_check(PLL_USB1);
	w8(REG(0x1034, 0x03) + 1, 0xE0);
}

static void miupll_init(void)
{
	rmw8(REG(MIUPLL, 0x09), 0xC0, 0);
	rmw8(REG(MIUPLL, 0x08) + 1, 0x03, 0);
	rmw8(REG(MIUPLL, 0x08), 0xC0, 0);
	w8(REG(MIUPLL, 0x08), 0x0C);
	rmw8(REG(MIUPLL, 0x09) + 1, 0xC0, 0);
	rmw8(REG(MIUPLL, 0x09) + 1, 0x03, 0);
	rmw8(REG(MIUPLL, 0x09) + 1, 0x1C, 0);
	rmw8(REG(MIUPLL, 0x07) + 1, 0x60, 0);
	rmw8(REG(MIUPLL, 0x07), 0xC0, 0);
	rmw8(REG(MIUPLL, 0x07) + 1, 0x1F, 0x04);
	w8x2(REG(MIUPLL, 0x12), 0xE781);
	w8(REG(MIUPLL, 0x13), 0x26);
	w8(REG(MIUPLL, 0x0A) + 1, 0x40);
	w8(REG(MIUPLL, 0x16), 0xBC);
	w8(REG(MIUPLL, 0x01) + 1, 0);
	delay_ticks(2400);
	pll_check(PLL_MIU);
}

void soc_clocks_switch(void)
{
	static const uint8_t regs[] = { 0x1C, 0x1F, 0x1E, 0x1D };
	unsigned int i;

	miupll_init();
	for (i = 0; i < ARRAY_SIZE(regs); i++)
		rmw16(REG(0x103E, regs[i]), 0x0E, 0x08);
	w8(REG(SYSPLL, 0x13), 0x45);
	w8(REG(SYSPLL, 0x0A) + 1, 0x40);
	w8(REG(SYSPLL, 0x16), 0xBC);
	w8(REG(SYSPLL, 0x01), 0);
	delay_ticks(2400);
	pll_check(PLL_SYS);
	w16(REG(0x1036, 0x12), 0x9E21);
	w8(REG(0x1036, 0x13), 0x22);

	rmw8(REG(CLKGEN, 0x17), 0x10, 0);
	w8(REG(CLKGEN, 0x17), 0x08);
	w8(REG(CLKGEN, 0x17), 0x18);
	w8(REG(L3BRIDGE, 0x01), 0x84);
	delay_ticks(TICKS_1MS);
	w8(REG(CLKGEN, 0x31), 0);
	w8(REG(CLKGEN, 0x61), 0x04);
	w8(REG(CLKGEN, 0x61), 0x15);
	w8(REG(CLKGEN, 0x60), 0x10);
	w8(REG(CLKGEN, 0x64), 0x09);
	w8x2(REG(CLKGEN, 0x71), 3);
	w8(REG(0x002A, 0x03), 0x38);
	w8(REG(0x002A, 0x0A), 3);
	w8(REG(CLKGEN, 0x61), 0x14);
	rmw8(REG(CLKGEN, 0x6A), 0x80, 0);
	delay_ticks(120);
}

static const struct trim trims[] = {
	TRIM(FUSE(0x50, 6), FUSE(0x50, 0), 6, PM_RTC, 0x23, 0, KEEP),
	TRIM(FUSE(0x53, 0), FUSE(0x50, 7), 6, PM_CLKGEN, 0x64, 1, KEEP),
	TRIM(FUSE(0x53, 0), FUSE(0x51, 7), 6, PMU, 0x7E, 0, KEEP),
	TRIM(FUSE(0x53, 0), FUSE(0x51, 13), 3, PMU, 0x79, 0, KEEP),
	SET(PMU, 0x7F, 0, 1),
	SET(PM_CLKGEN, 0x64, 0, 1),

	TRIM(FUSE(0x54, 12), FUSE(0x54, 0), 6, 0x1421, 0x45, 0, 0x20),
	TRIM(FUSE(0x54, 12), FUSE(0x54, 6), 6, 0x1421, 0x44, 4, 0x20),
	TRIM(FUSE(0x55, 9), FUSE(0x54, 13), 6, 0x1429, 0x45, 0, 0x20),
	TRIM(FUSE(0x55, 9), FUSE(0x55, 3), 6, 0x1429, 0x44, 4, 0x20),
	TRIM(FUSE(0x56, 6), FUSE(0x55, 10), 6, 0x1437, 0x45, 0, 0x20),
	TRIM(FUSE(0x56, 6), FUSE(0x56, 0), 6, 0x1437, 0x44, 4, 0x20),

	SET(0x1529, 0x0B, 0, 0x0010),
	SET(0x1529, 0x0E, 0, 0x0004),
	SET(0x1529, 0x46, 0, 0x2000),
	TRIM(FUSE(0x5E, 14), FUSE(0x5D, 14), 5, 0x1529, 0x2A, 7, 0x10),
	TRIM(FUSE(0x5E, 14), FUSE(0x5E, 3), 5, 0x1529, 0x3C, 4, 0x10),
	TRIM(FUSE(0x5E, 14), FUSE(0x5E, 8), 6, 0x1529, 0x50, 10, 0),

	TRIM(FUSE(0x62, 4), FUSE(0x62, 0), 2, 0x153F, 0x2A, 0, KEEP),
	TRIM(FUSE(0x62, 4), FUSE(0x62, 0), 2, 0x153F, 0x2A, 3, KEEP),
	SET(0x153F, 0x2A, 0x0024, 0),
	SET(0x1546, 0x2A, 0x0024, 0),
	SET(0x154F, 0x2A, 0x0024, 0),
	SET(0x1556, 0x2A, 0x0024, 0),
	TRIM(FUSE(0x62, 9), FUSE(0x62, 5), 2, 0x1546, 0x2A, 0, KEEP),
	TRIM(FUSE(0x62, 9), FUSE(0x62, 5), 2, 0x1546, 0x2A, 3, KEEP),
	TRIM(FUSE(0x62, 14), FUSE(0x62, 10), 2, 0x154F, 0x2A, 0, KEEP),
	TRIM(FUSE(0x62, 14), FUSE(0x62, 10), 2, 0x154F, 0x2A, 3, KEEP),
	TRIM(FUSE(0x63, 3), FUSE(0x62, 15), 2, 0x1556, 0x2A, 0, KEEP),
	TRIM(FUSE(0x63, 3), FUSE(0x62, 15), 2, 0x1556, 0x2A, 3, KEEP),

	TRIM(FUSE(0x63, 7), FUSE(0x63, 4), 3, 0x1535, 0x6E, 0, 4),
	TRIM(FUSE(0x63, 7), FUSE(0x63, 4), 3, 0x1535, 0x6E, 4, 4),
	TRIM(FUSE(0x63, 7), FUSE(0x63, 4), 3, 0x1535, 0x6E, 8, 4),
	TRIM(FUSE(0x63, 7), FUSE(0x63, 4), 3, 0x1535, 0x6E, 12, 4),
	TRIM(FUSE(0x63, 7), FUSE(0x63, 4), 3, 0x1535, 0x6F, 0, 4),

	TRIM(FUSE(0x64, 7), FUSE(0x64, 0), 7, 0x145B, 0x1A, 0, KEEP),
	TRIM(FUSE(0x64, 15), FUSE(0x64, 8), 7, 0x145B, 0x1B, 0, KEEP),
	TRIM(FUSE(0x65, 7), FUSE(0x65, 0), 7, 0x145B, 0x1C, 0, KEEP),
	TRIM(FUSE(0x66, 6), FUSE(0x65, 8), 7, 0x145B, 0x2C, 0, KEEP),
	TRIM(FUSE(0x69, 9), FUSE(0x68, 0), 5, 0x145A, 0x38, 0, KEEP),
	TRIM(FUSE(0x69, 9), FUSE(0x68, 5), 5, 0x145A, 0x19, 0, KEEP),
	TRIM(FUSE(0x69, 9), FUSE(0x68, 10), 5, 0x145A, 0x19, 8, KEEP),
	TRIM(FUSE(0x69, 9), FUSE(0x68, 15), 5, 0x145A, 0x1A, 0, KEEP),
	TRIM(FUSE(0x69, 9), FUSE(0x69, 4), 5, 0x145A, 0x1A, 8, KEEP),
};

void soc_trims(void)
{
	trims_apply(REG(CORNER, 0), trims, ARRAY_SIZE(trims));
}

void soc_emmc_setup(int wide)
{
	unsigned int i;

	for (i = 0x4F; i <= 0x59; i++)
		w16(REG(0x1104, i), i == 0x57 ? 0x09E5 : i == 0x59 ? 0x09DA : 0x09D5);
	rmw16(REG(CHIPTOP, 0x50), 0x8000, 0);
	rmw16(REG(0x103C, 0x61), 0x003F, wide ? 4 : 1);
	post(wide ? 0xD808 : 0xD807);
	rmw16(REG(0x141A, 0x0F), 0x7180, 0);
	if (r16(REG(CORNER, 0x40)) & 2) {
		w16(REG(0x141A, 0x0F), 0x6400);
		post(0xD810);
	} else {
		w16(REG(0x141A, 0x0F), 0x2400);
	}
	rmw16(REG(0x1133, 0x25), 0, 0x0020);
	rmw16(REG(CLKGEN2, 0x25), 0x007F, 0x0058);
}

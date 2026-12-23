/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ddr.h"
#include "soc_priv.h"

#define PHY_STATUS	REG(0x103C, 0x01)

static const struct ddr_chan chans[] = {
	{ 0x1647, 0x1642, 0x1F354000 },
	{ 0x164C, 0x1645, 0x1F356000 },
};

static const uint16_t masters[] = {
	0x1658, 0x1650, 0x1651, 0x1652, 0x1653, 0x1654, 0x1655, 0x1656, 0x1657, 0x165D,
};

const uint16_t ddr_dll[] = {
	AT(0x030, 1), 0xCB, AT(0x030, 1), 0xCF, AT(0x030, 1), 0xCB, AT(0x030, 1), 0xC3,
	AT(0x030, 1), 0xCB, AT(0x030, 1), 0xC3, AT(0x030, 1), 0xCB, AT(0x030, 1), 0xC2,
	WAIT_MS(1),
	AT(0x030, 1), 0xC0, AT(0x030, 1), 0x33C8,
	AT(0x038, 1), 0, AT(0x048, 1), 0xF0F1, AT(0x038, 1), 0x800,
	AT(0x045, 1), 1, AT(0x038, 1), 0x800,
	0
};

static void phy_pll(const struct ddr_chan *c, uint16_t v)
{
	static const uint8_t regs[] = { 0x46, 0x11, 0x2C, 0x2E };
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(regs); i++)
		w16(REG(c->phy, regs[i]), v);
}

static void phy_check(unsigned int n)
{
	const struct ddr_chan *c = &chans[n];
	uint16_t need = r16(REG(c->phy, 0x1D)) & 0x0200 ? 0x60 : 0x66, got;
	unsigned int tries;

	w8(REG(CHIPTOP, 0x75), 0);
	w8(REG(CHIPTOP, 0x75) + 1, 0x40);
	w8(REG(CHIPTOP, 0x76), 0);
	rmw8(REG(CHIPTOP, 0x77), 0x3F, 0);
	rmw8(REG(CHIPTOP, 0x77), 0, n ? 0x10 : 0x2C);
	if (n)
		w8(REG(0x1133, 0x32), 0x25);
	for (tries = 0;; tries++) {
		rmw8(REG(c->phy, 0x06) + 1, 0x0C, 0);
		rmw8(REG(c->phy, 0x06) + 1, 0, 0x08);
		got = r16(PHY_STATUS);
		if ((got & need) == need || tries == PLL_TRIES)
			break;
		phy_pll(c, 0xCA60);
		delay_ticks(120);
		phy_pll(c, 0xCA40);
		phy_pll(c, 0xCB40);
		delay_ticks(2400);
		phy_pll(c, 0xCA40);
		delay_ticks(2400);
	}
	pll_retried(PLL_DDR0 + n, tries, got);
}

void soc_ddr_init(void)
{
	unsigned int i, k;

	for (i = 0; i < ARRAY_SIZE(masters); i++)
		w16(REG(masters[i], 0x7F), 0x000D);
	for (i = 0; i < ARRAY_SIZE(chans); i++) {
		ddr_emit(&chans[i], ddr_set.pll[i], i);
		phy_check(i);
		ddr_emit(&chans[i], ddr_set.pll_on, i);
		ddr_channel(&chans[i], i);
	}
	ddr_start(chans, ARRAY_SIZE(chans));
	for (i = 0; i < ARRAY_SIZE(masters); i++)
		w16(REG(masters[i], 0x5E), 0x0023);
	for (k = 0x490; k <= 0x5F0; k += 0xB0)
		for (i = 0; i < ARRAY_SIZE(chans); i++)
			*(volatile uint32_t *)(chans[i].mc + k) = 1;
}

static void nudge_nibble(uint32_t reg, unsigned int shift, int delta)
{
	uint16_t v = r16(reg);

	rmw16(reg, 0xF << shift, nudge(v >> shift & 0xF, delta, 15) << shift);
}

/* the drivers' pull-up and pull-down strength */
void soc_ddr_drive(void)
{
	unsigned int i, half, reg, bits;
	int delta;

	for (i = 0; i < ARRAY_SIZE(chans); i++) {
		bits = r16(REG(CORNER, 0x60 + i)) >> (7 - i);
		for (half = 0; half < 2; half++) {
			if (!(bits >> (4 * half) & 8))
				continue;
			delta = drive_delta(bits >> (4 * half) & 7);
			for (reg = 0x23; reg < 0x2A; reg++) {
				nudge_nibble(REG(chans[i].phy, reg), half ? 0 : 8, delta);
				nudge_nibble(REG(chans[i].phy, reg), half ? 4 : 12, delta);
			}
		}
		half = ddr_set.lpddr4;
		if (!(bits >> (4 * half) & 8))
			continue;
		delta = drive_delta(bits >> (4 * half) & 7);
		for (reg = 0; reg < 12; reg += 4)
			nudge_nibble(REG(chans[i].phy, 0x0D), reg, delta);
	}
	rmw16(REG(0x1659, 0x20), 0, 0x2000);
}

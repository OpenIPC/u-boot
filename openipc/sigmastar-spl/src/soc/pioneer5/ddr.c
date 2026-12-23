/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ddr.h"
#include "soc_priv.h"

#define HALVES		REG(0x1610, 0x3E)
#define SIZE_CODE	REG(0x1659, 0x0D)

static const struct ddr_chan chan = { 0x1647, 0x1642, 0x1F354000 };

const uint16_t ddr_dll[] = {
	AT(0x030, 1), 0xCB, AT(0x030, 1), 0xCF, AT(0x030, 1), 0xCB, AT(0x030, 1), 0xC3,
	AT(0x030, 1), 0xCB, AT(0x030, 1), 0xC3, AT(0x030, 1), 0xCB,
	AT(0x0E0, 1), 0xC1, AT(0x0E0, 1), 0xC3, AT(0x0E0, 1), 0xC1, AT(0x0E0, 1), 0xC3,
	AT(0x0E0, 1), 0xC0,
	AT(0x030, 1), 0xC2,
	WAIT_MS(1),
	AT(0x030, 1), 0xC0,
	0
};

void soc_ddr_init(int resume)
{
	static const struct {
		uint8_t reg;
		uint16_t v;
	} ports[] = {
		{ 0x00, 0x220 }, { 0x01, 0x220 }, { 0x02, 0x220 }, { 0x14, 0x220 },
		{ 0x1F, 1 },
		{ 0x20, 0x220 }, { 0x21, 0x220 }, { 0x22, 0x220 }, { 0x25, 0x220 },
		{ 0x3F, 1 },
	};
	static const uint16_t masters[] = { 0x1658, 0x1650, 0x1651, 0x1652, 0x1654, 0x150A };
	static const uint8_t regs[][2] = {
		{ 0x7F, 4 }, { 0x14, 0 }, { 0x44, 0 }, { 0x13, 0x17 }, { 0x43, 0x17 },
	};
	unsigned int i, k;

	ddr_emit(&chan, ddr_set.pll[0], resume);
	ddr_channel(&chan, resume);
	ddr_start(&chan, 1);
	w16(REG(0x1610, 0x10), 2);
	w16(REG(0x1610, 0x30), 2);
	if (CFG_DDR_SET == NANYA_8G_2666 || CFG_DDR_SET == SAMSUNG_16G_2666)
		w16(HALVES, 0x73);
	for (i = 0; i < ARRAY_SIZE(ports); i++)
		w16(REG(0x1610, ports[i].reg), ports[i].v);
	for (k = 0; k < ARRAY_SIZE(regs); k++)
		for (i = k ? 1 : 0; i < ARRAY_SIZE(masters); i++)
			w16(REG(masters[i], regs[k][0]), regs[k][1]);
}

/* the drivers' pull-up and pull-down strength */
void soc_ddr_drive(void)
{
	unsigned int bits = r16(REG(EFUSE, 0x48)), half, reg, n, shift;
	uint32_t low = REG(chan.phy, 0x0D), top = REG(chan.phy, 0x16);
	int delta;

	for (half = 0; half < 2; half++) {
		if (!(bits >> (10 + 4 * half) & 1))
			continue;
		delta = 2 * drive_delta(bits >> (7 + 4 * half) & 7);
		shift = half ? 0 : 8;
		for (reg = 0x23; reg < 0x2A; reg++) {
			n = r16(REG(chan.phy, reg)) >> shift & 0x1F;
			rmw16(REG(chan.phy, reg), 0x1F << shift, nudge(n, delta, 31) << shift);
		}
	}
	if (bits >> 10 & 1) {
		delta = 2 * drive_delta(bits >> 7 & 7);
		for (reg = 0; reg < 3; reg++) {
			n = (r16(low) >> (4 * reg) & 0xF) | (r16(top) >> (13 + reg) & 1) << 4;
			n = nudge(n, delta, 31);
			rmw16(low, 0xF << (4 * reg), (n & 0xF) << (4 * reg));
			rmw16(top, 1 << (13 + reg), n >> 4 << (13 + reg));
		}
	}
	rmw16(REG(0x1659, 0x20), 0, 0x2000);
}

/* the low and the high 16 data lines are probed alone; MiB in all */
uint32_t soc_ddr_size(void)
{
	unsigned int code[2], i;

	for (i = 0; i < 2; i++) {
		w16(HALVES, i ? 0x73 : 0x71);
		rmw16(SIZE_CODE, 0x000F, 0);
		code[i] = dram_code();
	}
	if (!code[0] && !code[1])
		return 0;
	if (!code[0] || !code[1]) {
		i = !code[0];
		w16(HALVES, i ? 0xF3 : 0xF1);
		rmw16(SIZE_CODE, 0x000F, code[i] & 0xF);
		return 1u << code[i];
	}
	if (code[0] == code[1]) {
		w16(HALVES, 0);
		rmw16(SIZE_CODE, 0x000F, (code[0] + 1) & 0xF);
	} else {
		i = code[1] > code[0];
		w16(HALVES, i ? 0x33 : 0x31);
		rmw16(SIZE_CODE, 0x00FF, code[!i] << 4 | (code[i] & 0xF));
	}
	return (1u << code[0]) + (1u << code[1]);
}

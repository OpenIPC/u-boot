/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ddr.h"

#define MC_MSTR		0x000
#define MC_MRCTRL0	0x010
#define MC_MRCTRL1	0x014
#define MC_PWRCTL	0x030
#define MC_DFIMISC	0x1B0
#define MC_DBG1		0x304
#define MC_SWCTL	0x320
#define MR_WRITE	0x80000000u

#define PHY(c, n)	(REG((c)->phy, 0) + ((n) << 2))
#define PHY_LATCH	0x0F
#define CTL_RESET	0x00
#define CTL_MODE	0x10

static void mc_write(const struct ddr_chan *c, unsigned int off, uint32_t v)
{
	*(volatile uint32_t *)(c->mc + off) = v;
}

static void all(const struct ddr_chan *c, unsigned int n, unsigned int off, uint32_t v)
{
	while (n--)
		mc_write(c++, off, v);
}

static void wait(unsigned int n)
{
	while (n--)
		delay_ticks(TICKS_1MS);
}

static void latch(const struct ddr_chan *c, unsigned int n)
{
	static const uint8_t pulse[] = { 5, 0xF, 5 };
	unsigned int i, k;

	for (i = 0; i < ARRAY_SIZE(pulse); i++)
		for (k = 0; k < n; k++)
			w16(PHY(&c[k], PHY_LATCH), pulse[i]);
}

void ddr_emit(const struct ddr_chan *c, const uint16_t *t, int alt)
{
	unsigned int i, h, n;

	while ((h = *t++)) {
		n = h >> 9 & 0x3F;
		if (!n) {
			wait(h);
			continue;
		}
		if (h & 0x8000 && alt)
			t += n;
		for (i = 0; i < n; i++)
			w16(PHY(c, (h & 0x1FF) + i), *t++);
		if (h & 0x8000 && !alt)
			t += n;
	}
}

static void emit32(const struct ddr_chan *c, const uint32_t *t, int alt)
{
	uint32_t h, i, n;

	while ((h = *t++)) {
		n = h >> 12 & 0xFF;
		if (h >> 31 && alt)
			t += n;
		for (i = 0; i < n; i++)
			mc_write(c, (h & 0xFFF) + 4 * i, *t++);
		if (h >> 31 && !alt)
			t += n;
	}
}

void ddr_channel(const struct ddr_chan *c, int alt)
{
	const struct ddr_set *s = &ddr_set;
	unsigned int i;

	w16(REG(c->ctl, CTL_RESET), 3);
	mc_write(c, MC_SWCTL, 0);
	mc_write(c, MC_DBG1, 1);
	mc_write(c, MC_PWRCTL, 1);
	emit32(c, s->ddrc, alt);
	ddr_emit(c, s->lanes, alt);
	ddr_emit(c, ddr_dll, alt);
	ddr_emit(c, s->pads, alt);
	latch(c, 1);
	ddr_emit(c, s->start, alt);
	latch(c, 1);
	ddr_emit(c, s->finish, alt);
	for (i = 0; i < s->releases; i++)
		w16(REG(c->ctl, CTL_RESET), 0);
	mc_write(c, MC_DBG1, 0);
	mc_write(c, MC_PWRCTL, 0x100);
	mc_write(c, MC_SWCTL, 0);
	if (s->lpddr4)
		mc_write(c, MC_MRCTRL0, 0x18);
	else
		mc_write(c, MC_MRCTRL1, 0x0B03);
	mc_write(c, MC_DFIMISC, 0x1070);
}

void ddr_start(const struct ddr_chan *c, unsigned int n)
{
	const struct ddr_set *s = &ddr_set;
	const struct mr *m;
	unsigned int i;

	for (i = 0; i < n; i++)
		w16(REG(c[i].ctl, CTL_MODE), 1);
	wait(n);
	all(c, n, MC_DFIMISC, 0x1050);
	all(c, n, MC_DFIMISC, 0x1051);
	wait(n);
	if (!s->lpddr4) {
		all(c, n, MC_SWCTL, 1);
		wait(n);
	}
	for (m = s->mr; m < s->mr + s->mrs; m++) {
		if (m->wait)
			wait(n);
		all(c, n, MC_MRCTRL1, m->v);
		all(c, n, MC_MRCTRL0, MR_WRITE | m->start);
		wait(n);
		all(c, n, MC_MRCTRL0, m->end);
		wait(n);
	}
	if (s->lpddr4) {
		all(c, n, MC_SWCTL, 1);
		wait(n);
	}
	latch(c, n);
	for (i = 0; i < n; i++)
		w16(REG(c[i].ctl, CTL_MODE), 0x8000);
}

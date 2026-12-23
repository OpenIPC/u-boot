/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define SECURE_FUSED	0x0200
#define TZ_MAIN		0x1618
#define TZ_MAIN_COMMIT	REG(TZ_MAIN, 0x79)
#define TZ_SLOTS	16
#define SLOT_OPEN	0x0010

struct guard {
	uint32_t unlock;
	uint16_t bank;
	uint8_t slots;
};

static const struct guard guards[] = {
	{ REG(0x1610, 0x3D), 0x1619, 0x10 },
	{ REG(0x161D, 0x21), 0x161D, 0x10 },
	{ REG(0x161E, 0x21), 0x161E, 0x10 },
	{ REG(0x161A, 0x21), 0x161A, 0x10 },
	{ REG(0x1610, 0x3D), 0x1619, 0x00 },
	{ REG(0x161D, 0x21), 0x161D, 0x00 },
	{ REG(0x161E, 0x21), 0x161E, 0x00 },
	{ REG(0x161A, 0x21), 0x161A, 0x00 },
};

/* one bit for each device that only the secure world may reach */
static const struct {
	uint16_t bank;
	uint8_t bits;
} devices[] = {
	{ 0x11FF, 170 }, { 0x1679, 2 }, { 0x1202, 40 }, { 0x0002, 18 },
};

static void slot_open(const struct guard *g, unsigned int n)
{
	uint16_t was = r16(g->unlock) & 1;

	rmw16(g->unlock, 0, 1);
	rmw16(REG(g->bank, g->slots + n), 0, SLOT_OPEN);
	rmw16(REG(g->bank, 0x20), 0, 1);
	rmw16(g->unlock, 1, was);
}

void tz_open(uint32_t dram_size)
{
	unsigned int i, n;

	if (!(r16(REG(CORNER, 0x30)) & SECURE_FUSED))
		return;
	w16(REG(TZ_MAIN, 0x01), (dram_size >> 12) - 1);
	rmw16(REG(TZ_MAIN, 0x22), 0xFF00, 0);
	rmw16(TZ_MAIN_COMMIT, 0, 1);
	for (i = 0; i < ARRAY_SIZE(guards); i++)
		for (n = 0; n < TZ_SLOTS; n++)
			slot_open(&guards[i], n);
	w16(REG(TZ_MAIN, 0x46), 0);
	rmw16(TZ_MAIN_COMMIT, 0, 1);
	w16(REG(TZ_MAIN, 0x35), 0);
	rmw16(TZ_MAIN_COMMIT, 0, 1);
	for (i = 0; i < ARRAY_SIZE(devices); i++)
		for (n = 0; n < devices[i].bits; n++)
			rmw16(REG(devices[i].bank, n >> 4), 1u << (n & 15), 0);
}

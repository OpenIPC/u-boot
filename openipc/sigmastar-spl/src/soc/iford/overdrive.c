/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "soc_priv.h"
#include "../../../xz/xz_config.h"

#define ENV_AT		0x23F00000u
#define ENV_SIZE	0x1000
#define FAST_CORNER	243
#define STEP_MV		10
#define ZERO_MV		900

static const uint16_t core_mv[3][2][3] = {
	{ { 820, 920, 980 }, { 800, 890, 960 } },
	{ { 810, 910, 970 }, { 770, 870, 930 } },
	{ { 810, 910, 970 }, { 780, 880, 930 } },
};
static const uint16_t cpu_mv[3][2][3] = {
	{ { 0 } },
	{ { 800, 900, 970 }, { 770, 870, 940 } },
	{ { 790, 890, 950 }, { 760, 860, 920 } },
};

static uint16_t dac(uint16_t mv)
{
	if (mv == ZERO_MV)
		return 0;
	return mv > ZERO_MV ? 0x30 + (mv - ZERO_MV) / STEP_MV : 0x20 + (ZERO_MV - mv) / STEP_MV;
}

/* the value of overdrive=, or -1 */
static int wanted(void)
{
	static const char name[] = "overdrive=";
	const uint8_t *env = (const uint8_t *)ENV_AT;
	unsigned int head, i, n;

	for (head = 4; head <= 5; head++)
		if (xz_crc32(env + head, ENV_SIZE - head, 0) == *(const uint32_t *)ENV_AT)
			break;
	if (head > 5)
		return -1;
	for (i = head; i < ENV_SIZE - sizeof(name) - 1 && env[i]; i++) {
		if (!memcmp(env + i, name, sizeof(name) - 1)) {
			n = env[i + sizeof(name) - 1] - '0';
			return n < 3 && !env[i + sizeof(name)] ? (int)n : -1;
		}
		while (i < ENV_SIZE - 1 && env[i])
			i++;
	}
	return -1;
}

void overdrive(const struct store *from)
{
	static const uint8_t classes[4] = { 0, 1, 2, 1 };
	static const uint32_t synth[3] = { 0x5C28F6, 0x374BC6, 0x374BC6 };
	struct extent e = { .name = "ENV" };
	unsigned int kind = classes[r16(REG(CHIPTOP, 0x48)) >> 4 & 3];
	unsigned int fast = (r16(REG(CORNER, 0x0B)) & 0x3FF) >= FAST_CORNER;
	int n;

	if (!from->find || (from->init && from->init()) || from->find(&e, -1) ||
	    e.size < ENV_SIZE || from->read(&e, 0, ENV_AT, ENV_SIZE))
		return;
	n = wanted();
	if (n < 0)
		return;
	rmw16(REG(PM_VID, 0x64), 0, 1);
	w16(REG(PM_SAR, 0x73), 1);
	rmw16(REG(PM_SAR, 0x71), 0, 0x40);
	rmw16(REG(PM_SAR, 0x71), 0x3F, dac(core_mv[kind][fast][n]));
	if (kind) {
		rmw16(REG(PM_VID, 0x64), 0, 2);
		rmw16(REG(PM_SAR2, 0x7F), 0, 1);
		rmw16(REG(PM_SLEEP, 0x74), 0, 0x0100);
		rmw16(REG(PM_SAR2, 0x11), 0, 0x40);
		rmw16(REG(PM_SAR2, 0x11), 0x3F, dac(cpu_mv[kind][fast][n]));
	}
	cpu_pll(synth[n]);
	print("overdrive ");
	putch('0' + n);
	print("\r\n");
}

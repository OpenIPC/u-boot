/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "regs.h"
#include "sdmmc.h"

#define PAD(n)		REG(0x103E, n)
#define DRIVE		0x0080
#define PULL		0x0040
#define GPIO		0x0008
#define INPUT		0x0004
#define HIGH		0x0002

#define CLK		0x0F
#define CMD		0x10
#define D0		0x11
#define D1		0x12
#define D2		0x13
#define D3		0x14
#define DETECT		0x16
#define POWER		0x34

static const struct sd_step setup[] = {
	{ REG(0x101E, 0x50), 0x8000, 0x0000 },
	{ REG(0x1133, 0x25), 0x0000, 0x0080 },
	{ REG(0x1038, 0x43), 0x00FF, 0x005C },
	{ REG(0x103C, 0x7A), 0x0001, 0x0000 },
	{ REG(0x103C, 0x61), 0x0100, 0x0010 },
	{ PAD(DETECT), GPIO, INPUT },
	{ PAD(CLK), 0, DRIVE },
	{ PAD(CMD), 0, DRIVE },
	{ PAD(D0), 0, DRIVE },
	{ PAD(D1), 0, DRIVE },
	{ PAD(D2), 0, DRIVE },
	{ PAD(D3), 0, DRIVE },
	{ 0 }
};

static const struct sd_step off[] = {
	{ PAD(POWER), 0, GPIO },
	{ PAD(POWER), 0, HIGH },
	{ PAD(POWER), INPUT, 0 },
	{ PAD(CLK), 0, GPIO },
	{ PAD(CLK), INPUT | HIGH, 0 },
	{ PAD(CMD), 0, GPIO },
	{ PAD(CMD), INPUT | HIGH | PULL, 0 },
	{ PAD(D0), 0, GPIO },
	{ PAD(D0), INPUT | HIGH | PULL, 0 },
	{ PAD(D1), 0, GPIO },
	{ PAD(D1), INPUT | HIGH | PULL, 0 },
	{ PAD(D2), 0, GPIO },
	{ PAD(D2), INPUT | HIGH | PULL, 0 },
	{ PAD(D3), 0, GPIO },
	{ PAD(D3), INPUT | HIGH | PULL, 0 },
	{ 0 }
};

static const struct sd_step on[] = {
	{ PAD(POWER), HIGH, 0 },
	{ PAD(CLK), 0, INPUT },
	{ PAD(CMD), 0, INPUT | PULL },
	{ PAD(D0), 0, INPUT | PULL },
	{ PAD(D1), 0, INPUT | PULL },
	{ PAD(D2), 0, INPUT | PULL },
	{ PAD(D3), 0, INPUT | PULL },
	{ REG(0x103C, 0x61), 0x0000, 0x0001 },
	{ PAD(CLK), GPIO, 0 },
	{ PAD(CMD), GPIO, 0 },
	{ PAD(D0), GPIO, 0 },
	{ PAD(D1), GPIO, 0 },
	{ PAD(D2), GPIO, 0 },
	{ PAD(D3), GPIO, 0 },
	{ 0 }
};

static const struct sd_step slow[] = {
	{ REG(0x1038, 0x43), 0x003F, 0x001C },
	{ 0 }
};

static const struct sd_step fast[] = {
	{ REG(0x1038, 0x43), 0x003F, 0x0018 },
	{ 0 }
};

const struct sd_slot sd_slot = {
	.bank = 0x1413,
	.timing = 0x2400,
	.detect = PAD(DETECT),
	.detect_bit = 0x0001,
	.gen = 1,
	.off_ms = 50,
	.on_ms = 80,
	.setup = setup,
	.off = off,
	.on = on,
	.slow = slow,
	.fast = fast,
};

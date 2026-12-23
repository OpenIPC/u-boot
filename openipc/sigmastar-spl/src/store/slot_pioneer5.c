/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "regs.h"
#include "sdmmc.h"

static const struct sd_step setup[] = {
	{ REG(0x103E, 0x03), 0xFFF7, 0x0008 },
	{ REG(0x1419, 0x2E), 0x0002, 0x0000 },
	{ REG(0x103C, 0x08), 0x00FF, 0x0001 },
	{ 0 }
};

static const struct sd_step off[] = {
	{ REG(0x1419, 0x2E), 0x0002, 0x0000 },
	SD_WAIT(1),
	{ REG(0x103C, 0x0A), 0x0100, 0x0001 },
	{ 0 }
};

static const struct sd_step on[] = {
	{ REG(0x1419, 0x2E), 0x0002, 0x0000 },
	{ REG(0x103C, 0x0A), 0x0001, 0x0000 },
	{ 0 }
};

static const struct sd_step slow[] = {
	{ REG(0x1038, 0x43), 0x007F, 0x0000 },
	{ REG(0x1133, 0x25), 0x0000, 0x0080 },
	{ REG(0x1038, 0x43), 0x0000, 0x0040 },
	{ REG(0x1038, 0x43), 0x0000, 0x001C },
	{ 0 }
};

static const struct sd_step fast[] = {
	{ REG(0x1038, 0x43), 0x007F, 0x0000 },
	{ REG(0x1133, 0x25), 0x0000, 0x0080 },
	{ REG(0x1038, 0x43), 0x0000, 0x0040 },
	{ REG(0x1038, 0x43), 0x0000, 0x0018 },
	{ 0 }
};

const struct sd_slot sd_slot = {
	.bank = 0x1413,
	.timing = 0x0000,
	.detect = REG(0x103C, 0x0B),
	.detect_bit = 0x0001,
	.gen = 3,
	.off_ms = 80,
	.on_ms = 80,
	.setup = setup,
	.off = off,
	.on = on,
	.slow = slow,
	.fast = fast,
};

static const struct sd_step mmc_setup[] = {
	{ REG(0x101E, 0x50), 0x8000, 0x0000 },
	{ 0 }
};

static const struct sd_step mmc_clock[] = {
	{ REG(0x1038, 0x4B), 0x007F, 0x0000 },
	{ REG(0x1038, 0x4B), 0x0000, 0x0040 },
	{ REG(0x1133, 0x25), 0x0000, 0x0020 },
	{ REG(0x1038, 0x4B), 0x0000, 0x0018 },
	{ 0 }
};

static const struct sd_step mmc_reset[] = {
	{ REG(0x1410, 0x0E), 0x0000, 0x0002 },
	{ REG(0x1410, 0x0E), 0x0001, 0x0000 },
	SD_WAIT(5),
	{ REG(0x1410, 0x0E), 0x0000, 0x0001 },
	SD_WAIT(5),
	{ 0 }
};

static const struct sd_step mmc_pads4[] = {
	{ 0 }
};

static const struct sd_step mmc_pads8[] = {
	{ 0 }
};

const struct mmc_slot mmc_slot = {
	.bank = 0x1410,
	.timing = 0x2400,
	.timing_alt = 0x6400,
	.alt_bit = 0x0001,
	.func = 1,
	.gen = 3,
	.mode = 0x0021,
	.ctl = 0x0200,
	.idle = 0,
	.sectors = 1024,
	.setup = mmc_setup,
	.clock = mmc_clock,
	.reset = mmc_reset,
	.pads = { mmc_pads4, mmc_pads8 },
};

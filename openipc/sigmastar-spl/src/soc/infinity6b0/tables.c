/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"
#include "ddr_types.h"

static const struct ddr_type ddr2 = DDR2_TYPE(4);
static const struct ddr_type ddr3 = DDR3_1866_TYPE(4);

const struct ddr_board boards[] = {
	{ .bond = 0x01, .mode = 1, .pads = PADS_SAR, DDR2_SLOW },
	{ .bond = 0x02, .mode = 4, .pads = PADS_SAR, DDR3_1866 },
	{ .bond = 0x05, .mode = 1, .pads = PADS_SAR, DDR2_FAST },
	{ .bond = 0x0A, .mode = 4, .pads = PADS_PM, DDR3_1866 },
	{ .bond = 0x0B, .mode = 2, .pads = PADS_PM, DDR3_1866 },
	{ .bond = 0x0D, .mode = 1, .pads = PADS_PM, DDR2_FAST },
	{ .bond = 0x11, .mode = 3, .pads = PADS_SAR, DDR2_FAST },
	{
		.bond = 0x15, .mode = 3, .pads = PADS_SAR,
		.type = &ddr2, .dig_02 = 0x4F, .dig_03 = 0x1B50,
		.dig_06 = 0x9598, .dig_07 = 0x404C, .dig_08 = 0x0003,
		.ana_1d = 0x6060, .ana_28 = 0x1111, .ana_29 = 0x0099,
		.rd_lane = 0x1116, .rd_bit = { 0x3366, 0x6465, 0x2322, 0x5430 },
		.wr_bit = 0x44,
	},
	{ .bond = 0x19, .mode = 3, .pads = PADS_SAR, DDR2_SLOW },
};

const uint8_t board_count = ARRAY_SIZE(boards);

const struct setting arbiter[] = {
	{ MIU_DIG, 0x20, WORD, 0x811D }, { MIU_DIG, 0x21, WORD, 0x3010 },
	{ MIU_DIG, 0x22, WORD, 0x0400 }, { MIU_DIG, 0x24, WORD, 0xFFF9 },
	{ MIU_DIG, 0x25, WORD, 0x3210 }, { MIU_DIG, 0x26, WORD, 0x7654 },
	{ MIU_DIG, 0x27, WORD, 0xBA98 }, { MIU_DIG, 0x28, WORD, 0xFEDC },
	{ MIU_DIG, 0x2E, WORD, 0x0000 }, { MIU_DIG, 0x2A, WORD, 0xFFCD },
	{ MIU_DIG, 0x2C, WORD, 0x3000 },
	{ MIU_DIG, 0x30, WORD, 0x801D }, { MIU_DIG, 0x31, WORD, 0x3010 },
	{ MIU_DIG, 0x32, WORD, 0x0400 }, { MIU_DIG, 0x34, WORD, 0xFFFF },
	{ MIU_DIG, 0x35, WORD, 0x3210 }, { MIU_DIG, 0x36, WORD, 0x7654 },
	{ MIU_DIG, 0x37, WORD, 0xBA98 }, { MIU_DIG, 0x38, WORD, 0xFEDC },
	{ MIU_DIG, 0x3E, WORD, 0x0000 },
	{ MIU_DIG, 0x40, WORD, 0x811D }, { MIU_DIG, 0x41, WORD, 0x3010 },
	{ MIU_DIG, 0x42, WORD, 0x0400 }, { MIU_DIG, 0x44, WORD, 0xFFFF },
	{ MIU_DIG, 0x45, WORD, 0x3210 }, { MIU_DIG, 0x46, WORD, 0x7654 },
	{ MIU_DIG, 0x47, WORD, 0xBA98 }, { MIU_DIG, 0x48, WORD, 0xFEDC },
	{ MIU_DIG, 0x4A, WORD, 0xFF77 }, { MIU_DIG, 0x4E, WORD, 0x0000 },
	{ MIU_DIG, 0x50, WORD, 0x8015 }, { MIU_DIG, 0x51, WORD, 0x2008 },
	{ MIU_DIG, 0x52, WORD, 0x0400 }, { MIU_DIG, 0x54, WORD, 0xFFFF },
	{ MIU_DIG, 0x55, WORD, 0x3210 }, { MIU_DIG, 0x56, WORD, 0x7654 },
	{ MIU_DIG, 0x57, WORD, 0xBA98 }, { MIU_DIG, 0x58, WORD, 0xFEDC },
	{ MIU_DIG, 0x5E, WORD, 0x0000 },
	{ MIU_ANA2, 0x70, WORD, 0x0002 }, { MIU_ANA2, 0x71, WORD, 0x001E },
	{ MIU_ANA2, 0x74, WORD, 0x0018 }, { MIU_ANA2, 0x75, WORD, 0x4008 },
	{ MIU_ANA2, 0x76, WORD, 0x0202 }, { MIU_ANA2, 0x7C, WORD, 0xFFCD },
	{ MIU_DIG, 0x7F, WORD, 0x81D2 }, { MIU_DIG, 0x29, WORD, 0x0000 },
};

const uint8_t arbiter_count = ARRAY_SIZE(arbiter);

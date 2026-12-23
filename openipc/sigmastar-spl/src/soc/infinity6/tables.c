/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "../infinity6b0/soc_priv.h"
#include "../infinity6b0/ddr_types.h"

/* DDR3 packages: 0 the SDK's 1866, 1 the 1866 later on infinity6b0 too, 2 2133 */
static const struct ddr_type ddr2 = DDR2_TYPE(CFG_DDR_SET == 2 ? 3 : 4);

#if CFG_DDR_SET == 0

static const struct ddr_type ddr3 = {
	.name = "DDR3 1866", .synth = 0x1E8F5C, .start = 0x0F, .level = 4,
	.dig_01 = 0x03A3, .dig_04 = 0x20DD, .dig_05 = 0x2D76, .dig_0a = 0x8020,
	.dig_14 = 0x40,
	.timing = { 0x0D0D, 0x0620, 0x2D07, 0x0E09, 0x0E07, 0x0504, 0x0528,
		    0x0147, 0xE000, 0x0000, 0x0D00 },
	.ana_02 = 0x80, .ana_05 = 0x2200, .ana_07 = 0x89, .ana_1e = 0x9444,
	.ana_1f = 0xA044, .ana_25 = 0x6060, .ana_26 = 0x33, .ana_27 = 0x44,
	.ana_5c = 0x4444, .ana_2a = 0xC000, .drive = 0xAAAA,
};

#define DDR3 \
	.type = &ddr3, .dig_02 = 0x0E, .dig_03 = 0x1538, .dig_06 = 0xE7E9, \
	.dig_07 = 0x4147, .dig_08 = 0x1F14, .ana_1d = 0x6060, .ana_28 = 0x1122, \
	.rd_phase = { 0x0808, 0x0808 }, .rd_lane = 0x1313, \
	.rd_bit = { 0x3462, 0x6463, 0x5342, 0x7767 }, .wr_bit = 0x55
#define DDR3_0B \
	.type = &ddr3, .dig_02 = 0x0E, .dig_03 = 0x1538, .dig_06 = 0xE7E9, \
	.dig_07 = 0x4147, .dig_08 = 0x1F14, .ana_1d = 0x6066, .ana_28 = 0x1111, \
	.ana_29 = 0x000B, .rd_phase = { 0x0606, 0x0606 }, .rd_lane = 0x1312, \
	.rd_bit = { 0x8176, 0x8776, 0x5565, 0x8776 }, .wr_bit = 0x44

#elif CFG_DDR_SET == 1

static const struct ddr_type ddr3 = DDR3_1866_TYPE(3);

#define DDR3		DDR3_1866
#define DDR3_0B		DDR3_1866

#elif CFG_DDR_SET == 2

static const struct ddr_type ddr3 = {
	.name = "DDR3 2133", .synth = 0x1A67D7, .start = 0x1F, .level = 3,
	.dig_01 = 0x02A3, .dig_04 = 0x24EE, .dig_05 = 0x3287, .dig_0a = 0x8028,
	.dig_14 = 0xC0,
	.timing = { 0x0E0E, 0x0724, 0x3208, 0x100A, 0x0E08, 0x0604, 0x052A,
		    0x00AB, 0xE000, 0x0000, 0x0E00 },
	.dig2_40 = 0x40,
	.ana_02 = 0x08, .ana_05 = 0x2200, .ana_07 = 0x99, .ana_1e = 0x9222,
	.ana_1f = 0xA022, .ana_25 = 0x6060, .ana_26 = 0x22, .ana_27 = 0x22,
	.ana_5c = 0x2222, .ana_2a = 0xC000, .drive = 0x3333,
};

#define DDR3 \
	.type = &ddr3, .dig_02 = 0x55, .dig_03 = 0x1680, .dig_06 = 0xE80A, \
	.dig_07 = 0xC0AB, .dig_08 = 0x1124, .ana_1d = 0x6066, .ana_28 = 0x1111, \
	.ana_29 = 0x0009, .rd_phase = { 0x0606, 0 }, .rd_lane = 0x1414, \
	.rd_bit = { 0x2431, 0x5351, 0x5420, 0x5566 }, .wr_bit = 0x44
#define DDR3_0B		DDR3

#else
#error CFG_DDR_SET is 0, 1 or 2
#endif

const struct ddr_board boards[] = {
	{ .bond = 0x01, .mode = 1, .pads = PADS_SAR, DDR2_SLOW },
	{ .bond = 0x02, .mode = 4, .pads = PADS_SAR, DDR3 },
	{ .bond = 0x05, .mode = 1, .pads = PADS_SAR, DDR2_FAST },
	{ .bond = 0x0A, .mode = 4, .pads = PADS_PM, DDR3 },
	{ .bond = 0x0B, .mode = 2, .pads = PADS_PM, DDR3_0B },
};

const uint8_t board_count = ARRAY_SIZE(boards);

const struct setting arbiter[] = {
	{ MIU_DIG, 0x20, BYTES, 0x801D }, { MIU_DIG, 0x21, BYTES, 0xFF10 },
	{ MIU_DIG, 0x22, BYTES, 0x0400 }, { MIU_DIG, 0x24, BYTES, 0xFFF9 },
	{ MIU_DIG, 0x25, BYTES, 0x3210 }, { MIU_DIG, 0x26, BYTES, 0x7654 },
	{ MIU_DIG, 0x27, BYTES, 0xBA98 }, { MIU_DIG, 0x28, BYTES, 0xFEDC },
	{ MIU_DIG, 0x2E, BYTES, 0x0000 },
	{ MIU_DIG, 0x30, BYTES, 0x801D }, { MIU_DIG, 0x31, BYTES, 0x3010 },
	{ MIU_DIG, 0x32, BYTES, 0x0400 }, { MIU_DIG, 0x34, BYTES, 0xFFFF },
	{ MIU_DIG, 0x35, BYTES, 0x3210 }, { MIU_DIG, 0x36, BYTES, 0x7654 },
	{ MIU_DIG, 0x37, BYTES, 0xBA98 }, { MIU_DIG, 0x38, BYTES, 0xFEDC },
	{ MIU_DIG, 0x40, BYTES, 0x801D }, { MIU_DIG, 0x41, BYTES, 0x3010 },
	{ MIU_DIG, 0x42, BYTES, 0x0400 }, { MIU_DIG, 0x44, BYTES, 0xFFFF },
	{ MIU_DIG, 0x45, BYTES, 0x3210 }, { MIU_DIG, 0x46, BYTES, 0x7654 },
	{ MIU_DIG, 0x47, BYTES, 0xBA98 }, { MIU_DIG, 0x48, BYTES, 0xFEDC },
	{ MIU_DIG, 0x50, BYTES, 0x8015 }, { MIU_DIG, 0x51, BYTES, 0x2008 },
	{ MIU_DIG, 0x52, BYTES, 0x0400 }, { MIU_DIG, 0x54, BYTES, 0xFFFF },
	{ MIU_DIG, 0x55, BYTES, 0x3210 }, { MIU_DIG, 0x56, BYTES, 0x7654 },
	{ MIU_DIG, 0x57, BYTES, 0xBA98 }, { MIU_DIG, 0x58, BYTES, 0xFEDC },
	{ MIU_ANA2, 0x70, BYTES, 0x0002 }, { MIU_ANA2, 0x71, BYTES, 0x001E },
	{ MIU_ANA2, 0x74, BYTES, 0x0018 }, { MIU_ANA2, 0x75, BYTES, 0x4008 },
	{ MIU_ANA2, 0x76, BYTES, 0x0202 }, { MIU_ANA2, 0x7C, BYTES, 0xFFCD },
	{ MIU_DIG, 0x7F, BYTES, 0x81D2 }, { MIU_DIG, 0x29, BYTES, 0x0000 },
};

const uint8_t arbiter_count = ARRAY_SIZE(arbiter);

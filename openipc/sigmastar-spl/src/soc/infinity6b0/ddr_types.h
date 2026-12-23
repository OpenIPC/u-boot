/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef DDR_TYPES_H
#define DDR_TYPES_H

/* DRAM settings infinity6 and infinity6b0 have in common */
#define DDR2_TYPE(voltage) { \
	.name = "DDR2 1333", .synth = 0x298000, .ddr2 = 1, .start = 0x0F, .level = voltage, \
	.dig_01 = 0x0292, .dig_04 = 0x1E99, .dig_05 = 0x2777, .dig_0a = 0x8000, \
	.dig_14 = 0x70, \
	.timing = { 0x0909, 0x071E, 0x2707, 0x0908, 0x0905, 0x0304, 0x0528, \
		    0x0046, 0xE000, 0x0000, 0x0900 }, \
	.ana_02 = 0, .ana_05 = 0x1100, .ana_07 = 0x8F, .ana_1e = 0x9111, \
	.ana_1f = 0x1111, .ana_25 = 0, .ana_26 = 0x11, .ana_27 = 0x11, \
	.ana_5c = 0x1111, .ana_2a = 0x4000, .drive = 0xAAAA, \
}

#define DDR3_1866_TYPE(voltage) { \
	.name = "DDR3 1866", .synth = 0x1E8F5C, .start = 0x0F, .level = voltage, \
	.dig_01 = 0x02A3, .dig_04 = 0x20DD, .dig_05 = 0x2D76, .dig_0a = 0x8020, \
	.dig_14 = 0xB0, \
	.timing = { 0x0D0D, 0x0620, 0x2D07, 0x0E09, 0x0E07, 0x0504, 0x0528, \
		    0x0147, 0xE000, 0x0000, 0x0D00 }, \
	.ana_02 = 0x08, .ana_05 = 0x2200, .ana_07 = 0x97, .ana_1e = 0x9422, \
	.ana_1f = 0xA044, .ana_25 = 0x6060, .ana_26 = 0x33, .ana_27 = 0x22, \
	.ana_5c = 0x4444, .ana_2a = 0xC000, .drive = 0xAAAA, \
}

#define DDR2_SLOW \
	.type = &ddr2, .dig_02 = 0x53, .dig_03 = 0x1B50, .dig_06 = 0x95A8, \
	.dig_07 = 0x404C, .dig_08 = 0x0203, .ana_1d = 0x4040, .ana_28 = 0x1111, \
	.rd_phase = { 0x0303, 0x0303 }, .rd_lane = 0x1313, \
	.rd_bit = { 0x7688, 0x8798, 0x1222, 0x4312 }, .wr_bit = 0x44
#define DDR2_FAST \
	.type = &ddr2, .dig_02 = 0x53, .dig_03 = 0x1B28, .dig_06 = 0x9598, \
	.dig_07 = 0x4046, .dig_08 = 0x0003, .ana_1d = 0x7070, .ana_28 = 0x1111, \
	.rd_phase = { 0x0202, 0x0202 }, .rd_lane = 0x1313, \
	.rd_bit = { 0x789A, 0x989A, 0x3423, 0x5523 }, .wr_bit = 0x44
#define DDR3_1866 \
	.type = &ddr3, .dig_02 = 0x55, .dig_03 = 0x1570, .dig_06 = 0xE7E9, \
	.dig_07 = 0x4147, .dig_08 = 0x1F14, .ana_1d = 0x6066, .ana_28 = 0x1111, \
	.ana_29 = 0x000B, .rd_phase = { 0x0606, 0x0606 }, .rd_lane = 0x1212, \
	.rd_bit = { 0x3331, 0x6453, 0x5561, 0x8776 }, .wr_bit = 0x44

#endif

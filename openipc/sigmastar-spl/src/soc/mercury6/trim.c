/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define PM_ANA		0x0014

uint32_t efuse(unsigned int reg, unsigned int hi, unsigned int lo)
{
	uint32_t v = r16(REG(EFUSE, reg)) |
		     (uint32_t)r16(REG(EFUSE, reg + 1)) << 16;

	return v >> lo & ((1u << (hi - lo + 1)) - 1);
}

static void pmu_trim(void)
{
	if (SET(1, 0, 0, 1))
		rmw16(REG(PM_CLKGEN, 0x64), 0, 1);
	rmw16(REG(PM_ANA, 0x7F), 0, 1);
	rmw16(REG(PM_ANA, 0x79), 0x07, efuse(0x51, 14, 12));
	rmw16(REG(PM_ANA, 0x7E), 0x3F, efuse(0x51, 11, 6));
	rmw16(REG(PM_CLKGEN, 0x64), 0x3E, efuse(0x50, 12, 7) << 1);
}

static void usb_trim(unsigned int bank, uint32_t bias, uint32_t term)
{
	rmw16(REG(bank, 0x16), 0x8000, term << 15);
	rmw16(REG(bank, 0x17), 0x0007, term >> 1);
	rmw16(REG(bank, 0x14), 0x01E0, bias << 5);
}

static void dac_trim(unsigned int bank, uint16_t v)
{
	rmw16(REG(bank, 0x46), 0, 0x2000);
	rmw16(REG(bank, 0x50), 0xFC00, v & 0xFC00);
	rmw16(REG(bank, 0x0E), 0, 4);
	rmw16(REG(bank, 0x3C), 0x01F0, (v >> 5 & 0x1F) << 4);
	rmw16(REG(bank, 0x0B), 0, 0x10);
	rmw16(REG(bank, 0x2A), 0x0F80, (v & 0x1F) << 7);
}

static void lanes_trim(uint32_t reg, uint32_t v)
{
	unsigned int i;

	for (i = 0; i < 12; i += 2)
		rmw16(reg, 3 << i, v << i);
}

void soc_analog_trim(void)
{
	static const struct {
		uint8_t from, bit, to;
	} sensors[] = {
		{ 0x58, 0, 0x1A }, { 0x58, 8, 0x1B }, { 0x59, 0, 0x1C }, { 0x59, 8, 0x2C },
	};
	unsigned int i;

	if (efuse(0x50, 6, 6))
		rmw16(REG(PM_RTC, 0x23), 0x3F, efuse(0x50, 5, 0));
	if (efuse(0x51, 15, 15))
		pmu_trim();
	if (efuse(0x52, 8, 8))
		usb_trim(0x1421, efuse(0x52, 3, 0), efuse(0x52, 7, 4));
	if (efuse(0x53, 1, 1))
		usb_trim(0x1429, efuse(0x52, 12, 9), efuse(0x52, 16, 13));
	if (efuse(0x55, 0, 0)) {
		uint16_t v = efuse(0x54, 15, 0);

		dac_trim(0x1523, v);
		w16(REG(0x143A, 0x00), 0);
		dac_trim(0x143B, v);
	}
	if (efuse(0x57, 2, 2)) {
		rmw16(REG(0x151A, 0x30), 0, 0x0004);
		rmw16(REG(0x151A, 0x34), 0, 0x8000);
		rmw16(REG(0x151A, 0x42), 0x001F, efuse(0x56, 4, 0));
		rmw16(REG(0x151A, 0x42), 0x1F00, efuse(0x56, 9, 5) << 8);
		rmw16(REG(0x151A, 0x41), 0x00F0, efuse(0x56, 13, 10) << 4);
		rmw16(REG(0x151A, 0x40), 0x000F, efuse(0x56, 17, 14));
		rmw16(REG(0x1518, 0x2E), 0, 0x0007);
	}
	if (efuse(0x57, 5, 5))
		lanes_trim(REG(0x153E, 0x10), efuse(0x57, 4, 3));
	if (efuse(0x57, 8, 8))
		lanes_trim(REG(0x1546, 0x10), efuse(0x57, 7, 6));
	if (efuse(0x57, 13, 13)) {
		rmw16(REG(0x1535, 0x14), 0x1800, efuse(0x57, 12, 11) << 11);
		for (i = 0x45; i <= 0x49; i++)
			rmw16(REG(0x1535, i), 0x0003, efuse(0x57, 10, 9));
	}
	for (i = 0; i < ARRAY_SIZE(sensors); i++) {
		uint32_t v = efuse(sensors[i].from, sensors[i].bit + 7, sensors[i].bit);

		if (v & 0x80)
			rmw16(REG(0x145B, sensors[i].to), 0x7F, v & 0x7F);
	}
	if (efuse(0x5B, 9, 9)) {
		rmw16(REG(0x145A, 0x38), 0x001F, efuse(0x5A, 4, 0));
		rmw16(REG(0x145A, 0x19), 0x001F, efuse(0x5A, 9, 5));
		rmw16(REG(0x145A, 0x19), 0x1F00, efuse(0x5A, 14, 10) << 8);
		rmw16(REG(0x145A, 0x1A), 0x001F, efuse(0x5A, 19, 15));
		rmw16(REG(0x145A, 0x1A), 0x1F00, efuse(0x5A, 24, 20) << 8);
	}
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "soc_priv.h"

#define RTC_TRIES	100
#define RTC_ROUNDS	20

void soc_clocks_init(void)
{
	static const uint16_t usb[] = { 0x1421, 0x1429, 0x1437 };
	static const uint16_t synths[] = { 0x1201, 0x0001, 0x1001, 0x1678, 0x1670 };
	static const uint16_t resets[] = { 0x1001, 0x1670, 0x1201, 0x1678 };
	static const struct {
		uint8_t reg;
		uint16_t v;
	} gates[] = {
		{ 0x2B, 0xFFF9 }, { 0x2C, 0xFFFD }, { 0x2E, 0xFFFB }, { 0x2E, 0x1FFF },
		{ 0x2F, 0xFF3F }, { 0x2F, 0x00FF }, { 0x30, 0xFF00 },
	};
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(usb); i++)
		rmw16(REG(usb[i], 0x4E), 0, 0x8000);
	w8(REG(0x111B, 0x09), 0);
	delay_ticks(TICKS_100US);
	w8(REG(0x1030, 0x01) + 1, 0);
	delay_ticks(TICKS_1MS);
	post(0xB002);
	for (i = 0; i < ARRAY_SIZE(synths); i++) {
		w8x2(REG(synths[i], 0x16), 0x1100);
		w8x2(REG(synths[i], 0x6A), 0x1022);
	}
	for (i = 0; i < ARRAY_SIZE(resets); i++) {
		w8x2(REG(resets[i], 0x51), 0);
		w8(REG(resets[i], 0x52), i >= 2);
	}
	w8(REG(CLKGEN, 0x01), 0x04);
	w8(REG(CLKGEN, 0x01), 0x24);
	w8(REG(PM_CLKGEN, 0x20), 0x80);
	for (i = 0; i < ARRAY_SIZE(gates); i++)
		w8x2(REG(0x1001, gates[i].reg), gates[i].v);
	w8(REG(L3BRIDGE, 0x3A) + 1, 0x80);
	post(0xB012);
}

static void arm_pll(unsigned int bank, uint32_t synth)
{
	w8(REG(bank, 0x11) + 1, 1);
	w8(REG(bank, 0x61), synth >> 16);
	w8(REG(bank, 0x60) + 1, synth >> 8);
	w8(REG(bank, 0x60), synth);
	w8(REG(bank, 0x62), 1);
	w8(REG(bank, 0x11) + 1, 0);
}

void soc_cpu_clock_init(void)
{
	w8x2(REG(CPUPLL, 0x12), 0x0088);
	arm_pll(CPUPLL, 0x374BC7);
	w8(REG(CPUPLL, 0x51), 0x37);
	w8(REG(CPUPLL, 0x50) + 1, 0x4B);
	w8(REG(CPUPLL, 0x50), 0xC7);
	delay_ticks(TICKS_250US);
	w8(REG(0x1020, 0x7C), 1);
}

static int rtc_wait(unsigned int level, unsigned int tries)
{
	while ((r8(REG(PM_RTC, 0x31)) & 1) != level) {
		if (!--tries)
			return -1;
		delay_ticks(TICKS_100US);
	}
	return 0;
}

void rtc_latch(void)
{
	unsigned int i;

	for (i = 0; i < RTC_ROUNDS; i++) {
		w8(REG(PM_RTC, 0x30), 1);
		if (rtc_wait(1, i ? 256 : RTC_TRIES))
			continue;
		w8(REG(PM_RTC, 0x32), 1);
		if (!rtc_wait(0, RTC_TRIES))
			return;
	}
	print("RTC latch timed out\r\n");
}

void soc_plls_init(void)
{
	static const uint16_t banks[] = { 0x1037, 0x103B };
	static const uint16_t phys[] = { 0x1420, 0x141E };
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(banks); i++) {
		w8x2(REG(banks[i], 0x4A), 0x0003);
		w8x2(REG(banks[i], 0x4B), 0x0020);
		w8x2(REG(banks[i], 0x48), 0xC3C3);
		w8x2(REG(banks[i], 0x49), 0x0043);
		w8x2(REG(banks[i], 0x41), 0x0420);
		w8x2(REG(banks[i], 0x42), 0x0042);
		w8x2(REG(banks[i], 0x40), 0x2A81);
	}
	if (r8(REG(phys[0], 0x00)) & 0x18)
		for (i = 0; i < ARRAY_SIZE(phys); i++) {
			w8(REG(phys[i], 0x00), 0xC0);
			w8(REG(phys[i], 0x07), 0x11);
		}
	w8x2(REG(0x1039, 0x00), 0x7627);
	w8(REG(0x1039, 0x01), 0x42);
	w8(REG(0x1039, 0x33), 0);
	w8(REG(0x1039, 0x34), 2);
	w8(REG(0x1039, 0x37), 0);
	w8(REG(0x1039, 0x36), 0);
	w8(REG(0x141D, 0x00), 0);
	w8(REG(0x141D, 0x07), 0x11);
	w8x2(REG(0x141D, 0x0B), 0x999A);
	w8(REG(0x141D, 0x0C), 0x15);
}

void soc_clocks_switch(void)
{
	static const uint8_t regs[] = { 0x1A, 0x1D, 0x1B, 0x1E, 0x19, 0x1C };
	unsigned int i;

	w8(REG(MIUPLL, 0x01) + 1, 0);
	w8x2(REG(MIUPLL, 0x02), 0);
	w8x2(REG(MIUPLL, 0x03), 0x0027);
	w8x2(REG(MIUPLL, 0x04), 0x0010);
	for (i = 0; i < ARRAY_SIZE(regs); i++)
		w16(REG(0x103E, regs[i]), regs[i] == 0x1D ? 0x0A58 : 0x0A5A);
	w8x2(REG(0x1035, 0x12), 0x0088);
	arm_pll(0x1035, 0x451EB8);

	w8(REG(0x102E, 0x01) + 1, 0);
	w8x2(REG(0x102E, 0x02), 0x0100);
	w8x2(REG(0x102E, 0x03), 0x0018);
	w8(REG(0x102E, 0x04) + 1, 0);
	w8x2(REG(0x1506, 0x00), 0x1080);
	w8x2(REG(0x1506, 0x01), 0x1098);
	w8(REG(0x1506, 0x07), 0x11);
	w8(REG(0x1506, 0x08), 0x81);
	delay_ticks(TICKS_100US);
	w8(REG(0x102C, 0x01) + 1, 0);
	w8x2(REG(0x102C, 0x02), 0x0100);
	w8x2(REG(0x102C, 0x03), 0x001B);
	w8(REG(0x102C, 0x04) + 1, 0);
	w8(REG(0x102B, 0x11), 0x80);
	w8x2(REG(0x102B, 0x12), 0x108C);
	w8(REG(0x102B, 0x61), 0x45);
	w8(REG(0x102B, 0x60) + 1, 0x1E);
	w8(REG(0x102B, 0x60), 0xB8);
	w8(REG(0x102B, 0x62), 1);
	w8(REG(0x102B, 0x11) + 1, 0);

	rmw8(REG(CLKGEN, 0x17), 0x10, 0);
	w8(REG(CLKGEN, 0x17), 0x08);
	w8(REG(CLKGEN, 0x17), 0x18);
	w8(REG(CLKGEN, 0x20), 4);
	w8(REG(L3BRIDGE, 0x01), 0x84);
	delay_ticks(TICKS_1MS);
	w8(REG(CLKGEN, 0x31), 0);
	w8(REG(CLKGEN, 0x61), 0x04);
	w8(REG(CLKGEN, 0x61), 0x14);
	w8(REG(CLKGEN, 0x63) + 1, 0x04);
	w8(REG(CLKGEN, 0x63) + 1, 0x14);
	w8(REG(CLKGEN, 0x60), 0x10);
	w8(REG(CLKGEN, 0x32), 0x0E);
	w8(REG(CLKGEN, 0x32), 0x1E);
	w8(REG(PM_CLKGEN, 0x20) + 1, 0x14);
	w8(REG(PM_CLKGEN, 0x20) + 1, 0x34);
	w8(REG(0x100E, 0x72), 1);
	w8x2(REG(CLKGEN, 0x71), 3);
	w8(REG(0x002A, 0x03), 0x38);
	w8(REG(0x002A, 0x0A), 3);
	rmw8(REG(CLKGEN, 0x6A), 0x80, 0);
	w8(REG(0x103A, 0x01), 0);
	w8(REG(CLKGEN, 0x07), 0x10);
	delay_ticks(TICKS_250US);
}

/* measures the RC oscillator for the clock drivers */
void soc_rc_clock(void)
{
	uint16_t count;

	w8(REG(PM_RTC, 0x28), 1);
	w8(REG(PM_RTC, 0x49) + 1, 0x10);
	rtc_latch();
	w8(REG(PM_CLKGEN, 0x20), 0);
	w8(REG(PM_CLKGEN, 0x36), 2);
	count_start(9, 1);
	delay_ticks(120000);
	count = r16(REG(CHIPTOP, 0x71));
	w16(REG(0x0031, 0x00), count);
	w8(REG(PM_CLKGEN, 0x20), 0x80);
	w8(REG(PM_RTC, 0x28), 0);
	rtc_latch();
}

#define USB_PORT(valid, field, bank) \
	TRIM(valid, field, 7, bank, 0x49, 8, 0x28), \
	SET(bank, 0x42, 0x7F00, 0x4C00), \
	SET(bank, 0x49, 0x007F, 0x001F)
#define FOUR(valid, field, width, bank, reg, dflt) \
	TRIM(valid, field, width, bank, reg, 0, dflt), \
	TRIM(valid, field, width, bank, reg, 4, dflt), \
	TRIM(valid, field, width, bank, reg, 8, dflt), \
	TRIM(valid, field, width, bank, reg, 12, dflt), \
	TRIM(valid, field, width, bank, (reg) + 1, 0, dflt)

static const struct trim trims[] = {
	TRIM(FUSE(0x43, 5), FUSE(0x40, 0), 6, PM_CLKGEN, 0x64, 1, KEEP),
	TRIM(FUSE(0x43, 5), FUSE(0x41, 0), 6, PMU, 0x7E, 0, KEEP),
	TRIM(FUSE(0x43, 5), FUSE(0x41, 6), 7, PMU, 0x71, 8, KEEP),
	TRIM(FUSE(0x43, 5), FUSE(0x41, 13), 3, PMU, 0x79, 0, KEEP),
	SET(PMU, 0x7F, 0, 1),
	SET(PM_CLKGEN, 0x64, 0, 1),

	TRIM(FUSE(0x44, 12), FUSE(0x44, 0), 6, 0x1421, 0x45, 0, 0x20),
	TRIM(FUSE(0x44, 12), FUSE(0x44, 6), 6, 0x1421, 0x44, 4, 0x20),
	TRIM(FUSE(0x45, 9), FUSE(0x44, 13), 6, 0x1429, 0x45, 0, 0x20),
	TRIM(FUSE(0x45, 9), FUSE(0x45, 3), 6, 0x1429, 0x44, 4, 0x20),
	TRIM(FUSE(0x46, 6), FUSE(0x45, 10), 6, 0x1437, 0x45, 0, 0x20),
	TRIM(FUSE(0x46, 6), FUSE(0x46, 0), 6, 0x1437, 0x44, 4, 0x20),

	SET(0x1529, 0x0B, 0, 0x0010),
	SET(0x1529, 0x0E, 0, 0x0004),
	SET(0x1529, 0x46, 0, 0x2000),
	TRIM(FUSE(0x47, 7), FUSE(0x46, 7), 5, 0x1529, 0x2A, 7, 0x10),
	TRIM(FUSE(0x47, 7), FUSE(0x46, 12), 5, 0x1529, 0x3C, 4, 0x10),
	TRIM(FUSE(0x47, 7), FUSE(0x47, 1), 6, 0x1529, 0x50, 10, 0x1E),

	USB_PORT(FUSE(0x50, 7), FUSE(0x50, 0), 0x1421),
	USB_PORT(FUSE(0x50, 15), FUSE(0x50, 8), 0x1429),
	USB_PORT(FUSE(0x51, 7), FUSE(0x51, 0), 0x1437),

	TRIM(FUSE(0x4A, 2), FUSE(0x4A, 0), 2, 0x153F, 0x2A, 0, KEEP),
	TRIM(FUSE(0x4A, 2), FUSE(0x4A, 0), 2, 0x153F, 0x2A, 3, KEEP),
	TRIM(FUSE(0x4A, 5), FUSE(0x4A, 3), 2, 0x1546, 0x2A, 0, KEEP),
	TRIM(FUSE(0x4A, 5), FUSE(0x4A, 3), 2, 0x1546, 0x2A, 3, KEEP),
	FOUR(FUSE(0x4A, 9), FUSE(0x4A, 6), 3, 0x1534, 0x6E, 4),
	FOUR(FUSE(0x4A, 13), FUSE(0x4A, 10), 3, 0x1535, 0x6E, 4),
	FOUR(FUSE(0x4B, 2), FUSE(0x4A, 14), 4, 0x1534, 0x65, KEEP),
	FOUR(FUSE(0x4B, 7), FUSE(0x4B, 3), 4, 0x1535, 0x65, KEEP),

	TRIM(FUSE(0x4D, 2), FUSE(0x4C, 0), 5, 0x151A, 0x42, 0, KEEP),
	TRIM(FUSE(0x4D, 2), FUSE(0x4C, 5), 5, 0x151A, 0x42, 8, KEEP),
	TRIM(FUSE(0x4D, 2), FUSE(0x4C, 10), 4, 0x151A, 0x41, 4, KEEP),
	TRIM(FUSE(0x4D, 2), FUSE(0x4C, 14), 4, 0x151A, 0x40, 0, KEEP),
	SET(0x1518, 0x2E, 0, 0x0007),
	SET(0x151A, 0x30, 0, 0x0004),
	SET(0x151A, 0x34, 0, 0x8000),

	TRIM(FUSE(0x4F, 2), FUSE(0x4E, 7), 5, 0x101B, 0x30, 8, KEEP),
	TRIM(FUSE(0x4F, 2), FUSE(0x4E, 12), 6, 0x101B, 0x7E, 8, KEEP),
	TRIM(FUSE(0x4F, 9), FUSE(0x4F, 3), 6, PM_RTC, 0x23, 0, 0x1D),
	TRIM(FUSE(0x4F, 12), FUSE(0x4F, 10), 2, 0x103C, 0x07, 0, 1),
};

void soc_trims(void)
{
	trims_apply(REG(EFUSE, 0), trims, ARRAY_SIZE(trims));
}

void soc_emmc_setup(int wide)
{
	(void)wide;
	rmw16(REG(CHIPTOP, 0x50), 0x8000, 0);
	rmw16(REG(0x1410, 0x0F), 0x7180, 0);
	w16(REG(0x1410, 0x0F), r16(REG(CORNER, 0x40)) & 1 ? 0x6400 : 0x2400);
	rmw16(REG(0x1133, 0x25), 0, 0x0020);
	rmw16(REG(CLKGEN, 0x4B), 0x007F, 0x0058);
}

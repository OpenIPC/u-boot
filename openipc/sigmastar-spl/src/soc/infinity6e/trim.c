/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define RTC(n)		REG(PM_RTC, n)
#define RTC_TRIES	22
#define ISO_ROUNDS	1000
#define ISO_TICKS	24000
#define ISO_ACK		8

static void set(uint16_t bank, unsigned int n, unsigned int hi, unsigned int lo, uint16_t v)
{
	rmw16(REG(bank, n), ((1u << (hi - lo + 1)) - 1) << lo, v << lo);
}

static unsigned int bits(uint16_t v, unsigned int hi, unsigned int lo)
{
	return v >> lo & ((1u << (hi - lo + 1)) - 1);
}

/* walks the RTC's isolation handshake; any wrong answer starts it over */
static void rtc_iso(void)
{
	static const struct {
		uint8_t ctrl, ack;
	} steps[] = {
		{ 0, 0 }, { 1, ISO_ACK }, { 3, 0 }, { 7, ISO_ACK }, { 5, 0 }, { 1, ISO_ACK }, { 0, 0 },
	};
	unsigned int round, i;

	for (round = 0; round < ISO_ROUNDS; round++) {
		for (i = 0; i < ARRAY_SIZE(steps); i++) {
			w8(RTC(0x03), steps[i].ctrl);
			delay_ticks(ISO_TICKS);
			if ((r8(RTC(0x08)) & ISO_ACK) != steps[i].ack)
				break;
		}
		if (i == ARRAY_SIZE(steps)) {
			delay_ticks(TICKS_1MS);
			return;
		}
	}
	print("the RTC does not answer\r\n");
}

static unsigned int core_code(void)
{
	return bits(fuse(0x5A), 15, 13) | bits(fuse(0x5B), 2, 0) << 3;
}

static void rtc_powered(void)
{
	if (!(r16(REG(0x1524, 0x28)) & 1)) {
		if (fuse(0x58) & 0x8000) {
			set(PM_RTC, 0x23, 5, 0, bits(fuse(0x58), 13, 8));
		} else {
			set(PM_RTC, 0x23, 5, 0, 0x35);
			rtc_iso();
			print("RTC clock not trimmed\r\n");
		}
	}
	if (!(fuse(0x5B) & 0x80))
		return;
	set(PM_SAR, 0x79, 2, 0, bits(fuse(0x5B), 5, 3));
	set(PM_RTC, 0x25, 5, 0, core_code());
	set(PM_RTC, 0x24, 5, 0, bits(fuse(0x5A), 6, 1));
	set(PM_RTC, 0x26, 5, 0, bits(fuse(0x59), 5, 0));
	rtc_iso();
}

static void pm_powered(void)
{
	set(PM_SAR, 0x79, 2, 0, bits(fuse(0x5B), 5, 3));
	set(PM_SAR, 0x71, 13, 8, core_code());
	set(PM_SAR, 0x7E, 5, 0, bits(fuse(0x5A), 6, 1));
	rmw16(REG(PM_CLKGEN, 0x64), 0x3F, bits(fuse(0x59), 5, 0) << 1);
	rmw16(REG(PM_CLKGEN, 0x64), 0, 1);
	rmw16(REG(PM_SAR, 0x7F), 0, 1);
}

void soc_rtc_trim(void)
{
	unsigned int i;

	if (CFG_PM_TRIM) {
		pm_powered();
		return;
	}
	for (i = 0; i < RTC_TRIES; i++) {
		if (CFG_HW_REV == 0 || r16(RTC(0x15)) & 0x20) {
			rtc_powered();
			return;
		}
		delay_ticks(TICKS_100US);
	}
	print("the RTC has no power\r\n");
	pm_powered();
}

static void usb_trim(uint16_t v)
{
	set(0x1421, 0x16, 15, 15, bits(v, 12, 12));
	set(0x1421, 0x17, 2, 0, bits(v, 15, 13));
	set(0x1421, 0x14, 8, 5, bits(v, 11, 8));
}

static void phy_trim(uint16_t v, uint16_t next)
{
	if (CFG_FAST_INIT < 2)
		rmw16(REG(0x1523, 0x46), 0, 0x2000);
	set(0x1523, 0x50, 15, 10, bits(v, 15, 11) | bits(next, 0, 0) << 5);
	rmw16(REG(0x1523, 0x0E), 0, 4);
	set(0x1523, 0x3C, 8, 4, bits(v, 10, 6));
	rmw16(REG(0x1523, 0x0B), 0, 0x10);
	set(0x1523, 0x2A, 11, 7, bits(v, 5, 1));
}

static void eth_trim(uint16_t v, uint16_t next)
{
	rmw16(REG(0x1516, 0x30), 0, 4);
	rmw16(REG(0x1516, 0x34), 0, 0x8000);
	set(0x1516, 0x42, 4, 0, bits(v, 6, 2));
	set(0x1516, 0x42, 12, 8, bits(v, 11, 7));
	set(0x1516, 0x30, 10, 7, bits(v, 15, 12));
	set(0x1516, 0x40, 3, 0, bits(next, 3, 0));
	rmw16(REG(0x1514, 0x2E), 0, 1);
}

static void lanes(uint16_t bank, unsigned int n, unsigned int count, uint16_t v)
{
	unsigned int i;

	for (i = 0; i < count; i++)
		set(bank, n, 2 * i + 1, 2 * i, v);
}

void soc_analog_trim(void)
{
	uint16_t f = fuse(0x5F);

	if (fuse(0x5D) & 1)
		usb_trim(fuse(0x5C));
	if (fuse(0x5E) & 2)
		phy_trim(fuse(0x5D), fuse(0x5E));
	if (f & 0x10)
		eth_trim(fuse(0x5E), f);
	if (f & 0x80)
		lanes(0x120E, 0x0F, 6, bits(f, 6, 5));
	if (f & 0x8000) {
		set(0x1202, 0x14, 12, 11, bits(f, 14, 13));
		lanes(0x1205, 0x50, 5, bits(f, 12, 11));
	}
}

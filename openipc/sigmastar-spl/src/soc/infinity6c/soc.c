/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"
#include "uart.h"

#define UART_TRIES	256
#define RTC_TRIES	50
#define RTC_LATCHES	21

uint32_t efuse(unsigned int reg, unsigned int hi, unsigned int lo)
{
	uint32_t v = r16(REG(EFUSE, reg)) |
		     (uint32_t)r16(REG(EFUSE, reg + 1)) << 16;

	return v >> lo & ((1u << (hi - lo + 1)) - 1);
}

void uart_init(void)
{
	unsigned int i;

	for (i = 0; i < UART_TRIES; i++)
		if (r8(UART(UART_LSR)) & 0x40)
			break;
	w8(REG(CLKGEN, 0x31), 0);
	rmw16(REG(PM_CLKGEN, 0x09), 0x0800, 0);
	w16(REG(CHIPTOP, 0x53), 0x3210);
	rmw8(UART(UART_SRR), 1, 0);
	rmw8(UART(UART_SRR), 0, 1);
	w8(UART(UART_IER), 0);
	rmw8(UART(UART_MCR), 0, 0x10);
	for (i = 0; i < UART_TRIES; i++)
		if (!(r8(UART(UART_USR)) & 1))
			break;
	if (i < UART_TRIES) {
		rmw8(UART(UART_LCR), 0, 0x80);
		w8(UART(UART_THR), 0x5E);
		w8(UART(UART_IER), 0);
		rmw8(UART(UART_LCR), 0x80, 0);
	}
	w8(UART(UART_LCR), 3);
	rmw8(UART(UART_MCR), 0x10, 0);
	w8(UART(UART_FCR), 7);
	w16(REG(CHIPTOP, 0x53), 0x3012);
	w16(REG(CHIPTOP, 0x54), 0x54);
	w16(REG(CHIPTOP, 0x59), 0x87);
	rmw16(REG(PM_CLKGEN, 0x09), 0, 0x0800);
}

void soc_clocks_init(void)
{
	static const uint16_t synths[] = { 0x1201, 0x0001, 0x1001, 0x1678, 0x1670 };
	unsigned int i;

	w8(REG(0x111B, 0x09), 0);
	delay_ticks(TICKS_100US);
	w8(REG(0x1030, 0x01) + 1, 0);
	delay_ticks(CFG_FAST_INIT ? TICKS_250US : TICKS_1MS);
	post(0xB002);
	for (i = 0; i < sizeof(synths) / sizeof(synths[0]); i++) {
		w8x2(REG(synths[i], 0x16), 0x0100);
		w8x2(REG(synths[i], 0x6A), 0x1022);
	}
	w8(REG(CLKGEN, 0x01), 0x04);
	w8(REG(CLKGEN, 0x01), 0x24);
	w8(REG(PM_CLKGEN, 0x20), 0x80);
	w8(REG(0x1022, 0x3A) + 1, 0x80);

	post(0xB012);
}

void soc_disabled_check(void)
{
	uint16_t v = r16(REG(CORNER, 0x19));
	unsigned int rule = v & 3, variant = r16(REG(CORNER, 0x70)) >> 14, at;

	if (CFG_HW_REV >= 3 && (variant == 1 || variant == 2))
		halt("part of another chip variant");

	if (rule == 1 || rule == 2)
		at = 0x1A;
	else if (rule == 3 && ((v >> 8 & 3) == 1 || (v >> 8 & 3) == 2))
		at = 0x1C;
	else
		return;
	if (r16(REG(CORNER, at)) | r16(REG(CORNER, at + 1)))
		halt("part with disabled blocks");
}

void soc_reset_cause(void)
{
	if (r16(REG(0x0030, 0x02)) & 1)
		print("Reset: watchdog\r\n");
	else if (r16(REG(0x0006, 0x01)) & 1)
		print("Reset: software\r\n");
	else
		print("Reset: power-on\r\n");
}

void soc_cpu_clock_init(void)
{
	w8x2(REG(CPUPLL, 0x12), 0x0088);
	w8(REG(CPUPLL, 0x11) + 1, 1);
	w8(REG(CPUPLL, 0x61), 0x45);
	w8(REG(CPUPLL, 0x60) + 1, 0x1E);
	w8(REG(CPUPLL, 0x60), 0xB8);
	w8(REG(CPUPLL, 0x62), 1);
	w8(REG(CPUPLL, 0x11) + 1, 0);
	w8(REG(CPUPLL, 0x51), 0x45);
	w8(REG(CPUPLL, 0x50) + 1, 0x1E);
	w8(REG(CPUPLL, 0x50), 0xB8);
	delay_ticks(TICKS_250US);
	w8(REG(0x1020, 0x7C), 1);
	rmw8(REG(PM_CLKGEN, 0x30), 0, 0x10);
}

static void corner_select(void)
{
	int slow = (r16(REG(CORNER, 0x0B)) & 0x3FF) <= 0xF0 ||
		   (r16(REG(CORNER, 0x0A)) & 0x3FF) < 0x114;

	rmw16(REG(0x103E, 0x20), 0, 8);
	rmw16(REG(0x103E, 0x21), 0, 8);
	if (slow) {
		rmw16(REG(0x103E, 0x20), 0, 2);
		rmw16(REG(0x103E, 0x20), 4, 0);
	} else {
		rmw16(REG(0x103E, 0x20), 4, 0);
		rmw16(REG(0x103E, 0x20), 2, 0);
	}
	rmw16(REG(0x103E, 0x21), 4, 0);
	rmw16(REG(0x103E, 0x21), 2, 0);
}

static const struct {
	uint16_t bank;
	uint8_t reg;
	uint16_t val;
} arbiter[] = {
	{ 0x1650, 0x20, 0x1001 }, { 0x1650, 0x2D, CFG_HW_REV >= 2 ? 0x3F3F : 0x3FFF },
	{ 0x1650, 0x2E, 0xFCFF }, { 0x1650, 0x22, 0x5155 },
	{ 0x1650, 0x23, 0x5755 }, { 0x1650, 0x13, 0x0017 },
	{ 0x1650, 0x50, 0x1001 }, { 0x1650, 0x68, 0x3FFF },
	{ 0x1650, 0x69, 0xFCFF }, { 0x1650, 0x52, 0x5155 },
	{ 0x1650, 0x53, 0x5755 }, { 0x1650, 0x43, 0x0017 },
	{ 0x1651, 0x10, 0xF1BC }, { 0x1651, 0x40, 0xF1BC },
	{ 0x1651, 0x2D, 0xDFDD }, { 0x1651, 0x2E, 0xEB17 },
	{ 0x1651, 0x68, 0xDFDD }, { 0x1651, 0x69, 0xEB17 },
	{ 0x1651, 0x13, 0x0017 }, { 0x1651, 0x43, 0x0017 },
	{ 0x1651, 0x20, 0x2010 }, { 0x1651, 0x50, 0x2010 },
	{ 0x1651, 0x23, 0x5455 }, { 0x1651, 0x53, 0x5455 },
	{ 0x1651, 0x13, 0x0017 }, { 0x1651, 0x43, 0x0017 },
	{ 0x1652, 0x20, 0x1001 }, { 0x1652, 0x50, 0x1001 },
	{ 0x1652, 0x23, 0x0100 }, { 0x1652, 0x53, 0x0100 },
	{ 0x1652, 0x2D, 0xFCFF }, { 0x1652, 0x2E, 0xFCFF },
	{ 0x1652, 0x13, 0x0017 }, { 0x1652, 0x43, 0x0017 },
	{ 0x1658, 0x20, 0x8000 }, { 0x1658, 0x50, 0x8000 },
	{ 0x1658, 0x2D, 0x00C3 }, { 0x1658, 0x5D, 0x00C3 },
	{ 0x1658, 0x10, 0x0000 }, { 0x1658, 0x40, 0x0000 },
	{ 0x1658, 0x13, 0x0017 }, { 0x1658, 0x43, 0x0017 },
	{ 0x1610, 0x00, 0x00F0 }, { 0x1610, 0x01, 0xE201 },
	{ 0x1610, 0x02, 0x0201 }, { 0x1610, 0x10, 0x0003 },
	{ 0x1610, 0x11, 0x0210 }, { 0x1610, 0x19, 0xFF01 },
	{ 0x1610, 0x1B, 0x0001 }, { 0x1610, 0x1F, 0x0001 },
	{ 0x1610, 0x20, 0x00F0 }, { 0x1610, 0x21, 0xE201 },
	{ 0x1610, 0x22, 0x0201 }, { 0x1610, 0x30, 0x0003 },
	{ 0x1610, 0x31, 0x0210 }, { 0x1610, 0x39, 0xFF01 },
	{ 0x1610, 0x3B, 0x0001 }, { 0x1610, 0x3F, 0x0001 },
	{ 0x1610, 0x10, 0x0007 }, { 0x1610, 0x30, 0x0007 },
	{ 0x1610, 0x1F, 0x0001 }, { 0x1610, 0x3F, 0x0001 },
};

void soc_bus_init(void)
{
	unsigned int i;

	if (!CFG_HW_REV)
		corner_select();
	else if (!CFG_CORE_IDAC)
		soc_pmu_trim();
	for (i = 0; i < 3; i++) {
		uint32_t b = REG(0x1650 + i, 0);

		w8x2(b + (0x13 << 2), 0x001F);
		w8x2(b + (0x43 << 2), 0x001F);
		w8x2(b + (0x68 << 2), 0xAAAA);
		w8x2(b + (0x69 << 2), 0xAAAA);
		w8x2(b + (0x2D << 2), 0xAAAA);
		w8x2(b + (0x2E << 2), 0xAAAA);
		w8x2(b + (0x20 << 2), (0x1000 << i) | 8);
		w8x2(b + (0x50 << 2), (0x1000 << i) | 8);
	}
	w8x2(REG(0x1658, 0x13), 0x001F);
	w8x2(REG(0x1658, 0x43), 0x001F);
	w8(REG(0x1658, 0x2D), 0xFB);
	w8(REG(0x1658, 0x5D), 0xFB);
	w8x2(REG(0x1658, 0x20), 0x4020);
	w8x2(REG(0x1658, 0x21), 0x1080);
	w8x2(REG(0x1658, 0x50), 0x4020);
	w8x2(REG(0x1658, 0x51), 0x1080);
	for (i = 0; i < 6; i++)
		w8(REG(0x1610, i < 3 ? i : 0x20 + i - 3) + 1, 0x82);
	w8(REG(0x1610, 0x1F), 1);
	w8(REG(0x1610, 0x3F), 1);
	for (i = 0; i < sizeof(arbiter) / sizeof(arbiter[0]); i++)
		w16(REG(arbiter[i].bank, arbiter[i].reg), arbiter[i].val);
}

void soc_clocks_switch(void)
{
	rmw8(REG(CLKGEN, 0x17), 0x10, 0);
	w8(REG(CLKGEN, 0x17), 8);
	rmw8(REG(CLKGEN, 0x17), 0, 0x10);
	w8(REG(CLKGEN, 0x20), 4);
	w8(REG(0x1022, 0x01), 0x84);
	if (!CFG_FAST_INIT)
		delay_ticks(TICKS_1MS);
	w8(REG(CLKGEN, 0x31), 0);
	w8(REG(CLKGEN, 0x61), 4);
	w8(REG(CLKGEN, 0x61), 0x14);
	w8(REG(CLKGEN, 0x60), 0x10);
	w8(REG(CLKGEN, 0x32), 0x0E);
	rmw8(REG(CLKGEN, 0x32), 0, 0x10);
	w8x2(REG(CLKGEN, 0x71), 3);
	w8(REG(0x002A, 0x03), 0x38);
	w8(REG(0x002A, 0x0A), 3);
	rmw8(REG(CLKGEN, 0x6A), 0x80, 0);
	w8(REG(CLKGEN, 0x07), 0x10);
	delay_ticks(TICKS_250US);
}

static int rtc_wait(int level)
{
	unsigned int i;

	for (i = 0; i < RTC_TRIES; i++) {
		if ((r8(REG(PM_RTC, 0x31)) & 1) == level)
			return 0;
		if (CFG_HW_REV < 2 || i < RTC_TRIES - 1)
			delay_ticks(TICKS_100US);
	}
	return -1;
}

static int rtc_latch(int again)
{
	if (CFG_HW_REV >= 2) {
		w8(REG(PM_RTC, 0x32), 1);
		if (rtc_wait(0))
			return -1;
		if (again)
			rmw8(REG(PM_RTC, 0x35), 0, 1);
	}
	w8(REG(PM_RTC, 0x30), 1);
	if (rtc_wait(1))
		return -1;
	w8(REG(PM_RTC, 0x32), 1);
	if (rtc_wait(0))
		return -1;
	if (again && r8(REG(PM_RTC, 0x35)) & 1)
		rmw8(REG(PM_RTC, 0x35), 1, 0);
	return 0;
}

static void rtc_trim(void)
{
	unsigned int i;

	rmw16(REG(PM_RTC, 0x23), 0x3F, efuse(0x42, 5, 0));
	if (CFG_HW_REV >= 2) {
		w16(REG(PM_RTC, 0x33), 0x62);
		w16(REG(PM_RTC, 0x34), 0);
	}
	for (i = 0; i < (CFG_HW_REV >= 2 ? RTC_LATCHES : 1); i++)
		if (!rtc_latch(i))
			return;
	print("RTC trim timed out\r\n");
}

void soc_pmu_trim(void)
{
	uint32_t valid = efuse(0x41, 13, 13) ? ~0u : 0;

	rmw16(REG(PM_CLKGEN, 0x64), 0x3E, valid & efuse(0x40, 4, 0) << 1);
	rmw16(REG(0x0014, 0x7E), 0x3F, valid & efuse(0x40, 20, 15));
	rmw16(REG(0x0014, 0x79), 0x07, valid & efuse(0x41, 7, 5));
	rmw16(REG(0x0014, 0x7F), 0, 1);
	rmw16(REG(PM_CLKGEN, 0x64), 0, 1);
}

void soc_core_idac(void)
{
	soc_pmu_trim();
	rmw16(REG(0x103E, 0x1D), 0, 4);
	rmw16(REG(0x103E, 0x1D), 0, 8);
	rmw16(REG(0x103C, 0x40), 0, 1);
	w16(REG(0x0014, 0x73), 1);
	rmw16(REG(0x0014, 0x71), 0, 0x7A);
}

void soc_analog_trim(void)
{
	uint32_t valid, v;

	if (!CFG_HW_REV && !CFG_CORE_IDAC)
		soc_pmu_trim();

	if (efuse(0x42, 6, 6))
		rtc_trim();

	valid = efuse(0x42, 15, 15) ? ~0u : 0;
	rmw16(REG(0x1421, 0x14), 0x01E0, valid & efuse(0x42, 10, 7) << 5);
	v = valid & efuse(0x42, 14, 11);
	rmw16(REG(0x1421, 0x16), 0x8000, v << 15);
	rmw16(REG(0x1421, 0x17), 0x0007, v >> 1);

	valid = efuse(0x47, 2, 2) ? ~0u : 0;
	rmw16(REG(0x151A, 0x42), 0x001F, valid & efuse(0x46, 4, 0));
	rmw16(REG(0x151A, 0x42), 0x1F00, valid & efuse(0x46, 9, 5) << 8);
	rmw16(REG(0x151A, 0x41), 0x00F0, valid & efuse(0x46, 13, 10) << 4);
	rmw16(REG(0x151A, 0x40), 0x000F, valid & efuse(0x46, 17, 14));
	rmw16(REG(0x1518, 0x2E), 0, 0x0007);
	rmw16(REG(0x151A, 0x30), 0, 0x0004);
	rmw16(REG(0x151A, 0x34), 0, 0x8000);

	v = efuse(0x47, 5, 5) ? efuse(0x47, 4, 3) * 0x555 : 0;
	rmw16(REG(0x153F, 0x0F), 0x0FFF, v);
}

void soc_publish_package(unsigned int bond)
{
	uint16_t v = r16(REG(CORNER, 0x70));
	unsigned int hi = v >> 14;

	w16(REG(0x1004, 0x0F), bond << 8 | (v >> 2 & 3) << 13 |
			       (hi == 0 || hi == 3) << 15);
}

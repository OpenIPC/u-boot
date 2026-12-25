/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"
#include "uart.h"

#define UART_TRIES	256
#define CPU_800MHZ	0x451EB8

uint16_t efuse(unsigned int reg, unsigned int hi, unsigned int lo)
{
	uint32_t v = r16(REG(EFUSE, reg));

	if (hi > 15)
		v |= (uint32_t)r16(REG(EFUSE, reg + 1)) << 16;
	return v >> lo & ((1u << (hi - lo + 1)) - 1);
}

int efuse_bit(unsigned int reg, unsigned int bit)
{
	return r16(REG(EFUSE, reg)) >> bit & 1;
}

void uart_init(void)
{
	unsigned int i;

	for (i = 0; i < UART_TRIES; i++)
		if (r8(UART(UART_LSR)) & 0x40)
			break;
	w8(REG(CLKGEN, 0x31), 0);
	rmw16(REG(PM_SLEEP, 0x09), 0x0800, 0);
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
	} else {
		post(0x0BF1);
	}
	w8(UART(UART_LCR), 3);
	rmw8(UART(UART_MCR), 0x10, 0);
	w8(UART(UART_FCR), 7);
	w16(REG(CHIPTOP, 0x53), 0x3012);
	rmw16(REG(PM_SLEEP, 0x09), 0, 0x0800);
}

void cpu_pll(uint32_t synth)
{
	w8x2(REG(CPUPLL, 0x12), 0x0088);
	w8(REG(CPUPLL, 0x11) + 1, 1);
	w8(REG(CPUPLL, 0x61), synth >> 16);
	w8(REG(CPUPLL, 0x60) + 1, synth >> 8);
	w8(REG(CPUPLL, 0x60), synth);
	w8(REG(CPUPLL, 0x62), 1);
	w8(REG(CPUPLL, 0x11) + 1, 0);
	w8(REG(CPUPLL, 0x51), synth >> 16);
	w8(REG(CPUPLL, 0x50) + 1, synth >> 8);
	w8(REG(CPUPLL, 0x50), synth);
}

void soc_pm_clocks(void)
{
	w8(REG(0x001D, 0x00), 0);
	w8(REG(0x001D, 0x01), 0);
	w8x2(REG(0x001D, 0x02), 0x064B);
	w8x2(REG(0x001D, 0x03), 0);
	w16(REG(0x001D, 0x04), 0);
	w16(REG(0x001D, 0x05), 0);
	w16(REG(0x001D, 0x06), 0);
}

void soc_clocks_init(void)
{
	static const uint16_t usb[] = { 0x1201, 0x0001, 0x1001, 0x1678, 0x1670 };
	unsigned int i;

	rmw16(REG(0x103C, 0x60), 0x0180, 0x0080);
	w8(REG(XTAL_ATOP, 0x09), 0);
	w8(REG(CLKGEN, 0x17), 0x1C);
	w8(REG(CLKGEN, 0x20), 4);
	w8(REG(L3BRIDGE, 0x01), 0x84);
	w8(REG(CLKGEN, 0x07), 0x14);
	cpu_pll(CPU_800MHZ);
	if (r8(REG(UPLL0, 0x00)) & 0x18) {
		w8(REG(UPLL0, 0x00), 0xC0);
		w8(REG(UPLL0, 0x07), 0x11);
		w8(REG(UPLL1, 0x00), 0xC0);
		w8(REG(UPLL1, 0x07), 0x11);
	}
	w8x2(REG(0x1503, 0x59), 0x0180);
	w8(REG(0x002A, 0x03), 0x38);
	w8(REG(0x002A, 0x0A), 3);
	if (!r16(REG(PM_MODE, 0x03)))
		soc_pm_clocks();
	delay_ticks(2 * TICKS_100US);
	w8x2(REG(CLKGEN, 0x71), 0x0003);
	post(0xB002);
	for (i = 0; i < ARRAY_SIZE(usb); i++) {
		w8x2(REG(usb[i], 0x16), 0x0100);
		w8x2(REG(usb[i], 0x6A), 0x1022);
	}
	w8(REG(CLKGEN, 0x01), 0);
	w8(REG(CLKGEN, 0x01), 0x04);
	w8(REG(CLKGEN, 0x01), 0x14);
	w8(REG(L3BRIDGE, 0x3A) + 1, 0x80);
	rmw16(REG(0x1001, 0x17), 0, 1);
	rmw16(REG(0x0001, 0x17), 0, 1);
	w8(REG(CPU_WAKE, 0x7C), 1);
	post(0xB012);
}

void soc_flash_clocks(void)
{
	rmw8(REG(SOC_QSPI, 0x47), 1, 0);
	rmw16(REG(0x1007, 0x1A), 0, 1);
	rmw16(REG(0x1007, 0x34), 0, 1);
	rmw16(REG(QSPI_PAD, 0x2C), 0x0101, 0);
	rmw16(REG(0x100C, 0x48), 0x0001, 0);
	rmw16(REG(PM_RTC, 0x0F), 0, 1);
	rmw8(REG(PM_SLEEP, 0x30), 0, 0x10);
}

int resume_wanted(void)
{
	return !(r16(REG(WDT, 0x02)) & 1) && (r16(REG(PM_RTC, 0x42)) & 0xFFF0) == 0xCBA0;
}

void soc_reset_cause(void)
{
	if (r16(REG(WDT, 0x02)) & 1)
		print("Reset: watchdog\r\n");
	else if (resume_wanted())
		print("Reset: resume\r\n");
	else if (r16(REG(PMPOR, 0x01)) & 1)
		print("Reset: software\r\n");
	else
		print("Reset: power-on\r\n");
}

/* a feature is fused off when its two bits differ */
static int off(uint16_t v, unsigned int at)
{
	v = v >> at & 3;
	return v == 1 || v == 2;
}

void soc_region_check(void)
{
	if (off(r16(REG(CORNER, 0x70)), 8))
		halt("part for another region");
}

void soc_disabled_check(void)
{
	uint16_t v = r16(REG(CORNER, 0x19));
	unsigned int at;

	if (off(v, 0))
		at = 0x1A;
	else if ((v & 3) == 3 && off(v, 8))
		at = 0x1C;
	else
		return;
	if (r16(REG(CORNER, at)) | r16(REG(CORNER, at + 1)))
		halt("part with disabled blocks");
}

static void put(uint32_t reg, unsigned int width, unsigned int shift, uint16_t v)
{
	uint16_t mask = ((1u << width) - 1) << shift;

	rmw16(reg, mask, v << shift & mask);
}

static void sar_trim(void)
{
	int ok = efuse_bit(0x43, 12);
	unsigned int i;

	put(REG(PM_SLEEP, 0x64), 6, 1, ok ? efuse(0x40, 5, 0) : 0);
	put(REG(PM_SAR, 0x7E), 6, 0, ok ? efuse(0x41, 5, 0) : 0);
	put(REG(PM_SAR, 0x71), 7, 8, ok ? efuse(0x41, 12, 6) : 0);
	put(REG(PM_SAR, 0x79), 3, 0, ok ? efuse(0x41, 15, 13) : 0);
	for (i = 0; i < 16; i += 4)
		put(REG(PM_SAR2, 0x21), 4, i, ok ? efuse(0x42, i + 3, i) : 0);
	if (ok)
		put(REG(PM_SLEEP, 0x3F), 1, 1, efuse(0x43, 5, 5));
	rmw16(REG(PM_SAR, 0x7F), 0, 1);
}

static void pm_pads(void)
{
	static const uint8_t bits[][2] = {
		{ 0x21, 5 }, { 0x26, 5 }, { 0x42, 8 }, { 0x42, 12 }, { 0x26, 0 },
		{ 0x21, 10 }, { 0x1C, 10 }, { 0x43, 0 }, { 0x24, 11 }, { 0x45, 8 },
		{ 0x25, 0 }, { 0x22, 0 }, { 0x22, 5 }, { 0x46, 4 }, { 0x45, 0 }, { 0x23, 4 },
	};
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(bits); i++)
		rmw16(REG(PM_SLEEP, bits[i][0]), 0, 1u << bits[i][1]);
}

static void utmi_trim(void)
{
	unsigned int kind = r16(REG(CORNER, 0x3E)) >> 8 & 3;
	int ok = efuse_bit(0x44, 12);
	uint16_t level = ok ? efuse(0x44, 5, 0) : 0x1E;
	uint16_t slope = ok ? efuse(0x44, 11, 6) : 0x1C;

	if (kind == 1 || kind == 2) {
		rmw16(REG(UTMI0, 0x47), 0x0400, 0);
		rmw16(REG(UTMI0, 0x4D), 0x4000, 0);
		rmw16(REG(UTMI0, 0x00), 0, 0x8000);
		rmw16(REG(UTMI0, 0x47), 0, 0x0400);
		put(REG(UTMI0, 0x45), 6, 0, level);
		put(REG(UTMI0, 0x47), 6, 0, level);
		put(REG(UTMI0, 0x48), 6, 0, level);
		rmw16(REG(UTMI0, 0x4E), 0, 0x4000);
		put(REG(UTMI0, 0x44), 6, 4, slope);
		put(REG(UTMI0, 0x45), 6, 0, efuse_bit(0x46, 3) ? efuse(0x45, 18, 13) : 0x16);
	} else {
		put(REG(UTMI0, 0x45), 6, 0, level);
		put(REG(UTMI0, 0x47), 6, 0, level);
		put(REG(UTMI0, 0x48), 6, 0, level);
		put(REG(UTMI0, 0x44), 6, 4, slope);
	}
	put(REG(UTMI0, 0x49), 7, 8, efuse_bit(0x45, 4) ? efuse(0x44, 19, 13) : 0x22);
	put(REG(UTMI0, 0x42), 7, 8, efuse_bit(0x45, 12) ? efuse(0x45, 11, 5) : 0x6C);
}

static void codec_trim(void)
{
	int ok = efuse_bit(0x4C, 2);
	uint16_t v = ok ? efuse(0x4C, 1, 0) : 0;

	put(REG(0x153F, 0x2A), 2, 0, v);
	put(REG(0x153F, 0x2A), 2, 3, v);

	ok = efuse_bit(0x4F, 2);
	put(REG(0x151A, 0x42), 5, 0, ok ? efuse(0x4E, 4, 0) : 0);
	put(REG(0x151A, 0x42), 5, 8, ok ? efuse(0x4E, 9, 5) : 0);
	put(REG(0x151A, 0x41), 4, 4, ok ? efuse(0x4E, 13, 10) : 0);
	put(REG(0x151A, 0x40), 4, 0, ok ? efuse(0x4E, 17, 14) : 0);
	rmw16(REG(0x1518, 0x2E), 0, 7);
	rmw16(REG(0x151A, 0x30), 0, 4);
	rmw16(REG(0x151A, 0x34), 0, 0x8000);
	put(REG(0x1034, 0x17), 1, 15, efuse_bit(0x52, 1) ? efuse(0x52, 0, 0) : 0);
}

void soc_usb_idle(void)
{
	rmw16(REG(UTMI0, 0x4D), 0x60, 0);
	rmw16(REG(UTMI0, 0x4D), 0, 0x20);
	w8(REG(0x1132, 0x04), 0);
}

void soc_analog_trim(void)
{
	sar_trim();
	if (!r16(REG(PM_MODE, 0x03)))
		pm_pads();
	w8(REG(CLKGEN, 0x31), 0);
	w8(REG(CLKGEN, 0x61), 0x04);
	w8(REG(CLKGEN, 0x61), 0x14);
	w8(REG(CLKGEN, 0x60), 0x10);
	rmw8(REG(CLKGEN, 0x6A), 0x80, 0);
	utmi_trim();
	codec_trim();
	soc_usb_idle();
	rmw16(REG(EMI, 0x7F), 0, 0x0800);
	put(REG(TZMISC, 0x10), 2, 4, 1);
}

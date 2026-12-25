/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"
#include "uart.h"

#define UART_TRIES	256
#define CPU_800MHZ	0x451EB8

struct step {
	uint16_t bank;
	uint8_t reg;
	uint16_t v;
};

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

/* the console through the UART's DMA FIFO, where TF-A writes its own */
void urdma_on(void)
{
	w8(REG(URDMA, 0x00), 2);
	w8(REG(URDMA, 0x00), 3);
	w8(REG(URDMA, 0x00), 2);
	w8(REG(URDMA, 0x1A), 1);
	w8(REG(URDMA, 0x16), 1);
	w8(REG(URDMA, 0x1D), 1);
}

void urdma_off(void)
{
	uart_drain();
	rmw16(REG(URDMA, 0x00), 0x000C, 0);
	rmw16(REG(URDMA, 0x00), 0x0002, 0);
}

void uart_init(void)
{
	unsigned int i;

	for (i = 0; i < UART_TRIES; i++)
		if (r8(UART(UART_LSR)) & 0x40)
			break;
	rmw16(REG(PM_SLEEP, 0x09), 0x0800, 0);
	w16(REG(CHIPTOP, 0x53), 0x3210);
	rmw8(UART(UART_SRR), 1, 0);
	rmw8(UART(UART_SRR), 0, 1);
	w8(UART(UART_IER), 0);
	rmw8(UART(UART_MCR), 0, 0x10);
	for (i = 0; i < UART_TRIES; i++)
		if (!(r8(UART(UART_USR)) & 1))
			break;
	w8(REG(CLKGEN, 0x31), 0);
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
	urdma_on();
}

static void cpu_pll(uint32_t synth)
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

static const struct step plls[] = {
	{ 0x1037, 0x48, 0x45D0 }, { 0x1037, 0x49, 0x0017 }, { 0x1037, 0x40, 0x0A81 },
	{ 0x1037, 0x41, 0x0420 }, { 0x1037, 0x42, 0x0042 },
	{ UPLL0, 0x00, 0x11F0 }, { UPLL0, 0x00, 0x11B0 }, { UPLL0, 0x00, 0x1080 },
	{ UPLL0, 0x01, 0x1498 }, { UPLL0, 0x0B, 0x0000 }, { UPLL0, 0x0C, 0x0008 },
	{ UPLL0, 0x07, 0x0017 },
	{ 0x1039, 0x00, 0x3B13 }, { 0x1039, 0x01, 0x0021 }, { 0x1039, 0x36, 0x0000 },
	{ 0x1039, 0x32, 0x0001 }, { 0x1039, 0x33, 0x0000 }, { 0x1039, 0x34, 0x0002 },
	{ 0x1039, 0x35, 0x0000 }, { 0x1039, 0x37, 0x0000 }, { 0x1039, 0x31, 0x0000 },
	{ 0x1035, 0x60, 0x7F44 }, { 0x1035, 0x61, 0x0027 }, { 0x1035, 0x62, 0x0001 },
	{ 0x1035, 0x11, 0x0080 }, { 0x1035, 0x14, 0x0000 }, { 0x1035, 0x12, 0x1088 },
};

void soc_clocks_init(void)
{
	static const uint16_t bridges[] = { 0x1201, 0x0001, 0x1001, 0x1678, 0x1670 };
	unsigned int i;

	rmw16(REG(0x1001, 0x17), 0, 1);
	w16(REG(XTAL_ATOP, 0x09), 0);
	w16(REG(0x1030, 0x01), 0);
	cpu_pll(CPU_800MHZ);
	for (i = 0; i < ARRAY_SIZE(plls); i++)
		w16(REG(plls[i].bank, plls[i].reg), plls[i].v);
	w8(REG(0x1035, 0x18), 1);
	w16(REG(0x1036, 0x02), 0x0100);
	w16(REG(0x1036, 0x03), 0x0013);
	w16(REG(0x1036, 0x01), 0);
	delay_ticks(2 * TICKS_100US);
	w8x2(REG(CLKGEN, 0x71), 0x0003);
	post(0xB002);
	for (i = 0; i < ARRAY_SIZE(bridges); i++) {
		w8x2(REG(bridges[i], 0x16), 0x0100);
		w8x2(REG(bridges[i], 0x6A), 0x1022);
	}
	w8(REG(CLKGEN, 0x01), 0x04);
	w8(REG(CLKGEN, 0x01), 0x24);
	w8(REG(L3BRIDGE, 0x3A) + 1, 0x80);
	rmw16(REG(0x1001, 0x17), 0, 1);
	rmw16(REG(0x0001, 0x17), 0, 1);
	w8(REG(0x1020, 0x7C), 1);
	post(0xB012);
}

void soc_flash_clocks(void)
{
	rmw8(REG(SOC_QSPI, 0x47), 1, 0);
	rmw8(REG(SOC_FSP, 0x03), 1, 0);
	rmw16(REG(0x1007, 0x1A), 0, 1);
	rmw16(REG(0x1007, 0x34), 0, 1);
	rmw16(REG(QSPI_PAD, 0x2C), 0x0111, 0x0101);
	rmw16(REG(0x100C, 0x48), 1, 0);
	rmw8(REG(SOC_QSPI, 0x0A), 1, 0);
	w16(REG(SOC_QSPI, 0x66), 0x30);
	w16(REG(SOC_QSPI, 0x67), 0x8000);
}

void soc_rtc_pll(void)
{
	w8(REG(0x001D, 0x00), 0);
	w8(REG(0x001D, 0x01), 0);
	w8x2(REG(0x001D, 0x02), 0x064B);
	w8x2(REG(0x001D, 0x03), 0);
	w16(REG(0x001D, 0x04), 0);
	w16(REG(0x001D, 0x05), 0);
	w16(REG(0x001D, 0x06), 0);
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
	if (off(r16(REG(CORNER, 0x70)), 14))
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

static void sar_trim(void)
{
	int ok = efuse_bit(0x42, 5);

	put(REG(PM_SLEEP, 0x64), 6, 1, ok ? efuse(0x40, 5, 0) : 0);
	put(REG(PM_SAR, 0x7E), 6, 0, ok ? efuse(0x41, 5, 0) : 0);
	put(REG(PM_SAR, 0x79), 3, 0, ok ? efuse(0x41, 8, 6) : 0);
	put(REG(PM_SLEEP, 0x3F), 1, 1, ok ? efuse(0x41, 14, 14) : 0);
	rmw16(REG(PM_SAR, 0x7F), 0, 1);
	rmw16(REG(PM_SLEEP, 0x64), 0, 1);
}

static void usb_trim(void)
{
	int ok = efuse_bit(0x43, 8);
	uint16_t v = ok ? efuse(0x43, 7, 4) : 2;

	put(REG(UTMI0, 0x14), 4, 5, ok ? efuse(0x43, 3, 0) : 0);
	put(REG(UTMI0, 0x17), 3, 0, v >> 1);
	put(REG(UTMI0, 0x16), 1, 15, v);
}

static void ephy_trim(void)
{
	int ok = efuse_bit(0x46, 2);

	put(REG(0x151A, 0x42), 5, 0, ok ? efuse(0x45, 4, 0) : 0);
	put(REG(0x151A, 0x42), 5, 8, ok ? efuse(0x45, 9, 5) : 0);
	put(REG(0x151A, 0x41), 4, 4, ok ? efuse(0x45, 13, 10) : 0);
	put(REG(0x151A, 0x40), 4, 0, ok ? efuse(0x45, 17, 14) : 0);
	rmw16(REG(0x1518, 0x2E), 0, 7);
	rmw16(REG(0x151A, 0x30), 0, 4);
	rmw16(REG(0x151A, 0x34), 0, 0x8000);
}

void soc_analog_trim(void)
{
	uint16_t v;

	sar_trim();
	if ((r16(REG(PM_MODE, 0x18)) & 7) != 1)
		pm_pads();
	w8(REG(CLKGEN, 0x31), 0);
	w8(REG(CLKGEN, 0x61), 0x04);
	w8(REG(CLKGEN, 0x61), 0x14);
	w8(REG(CLKGEN, 0x60), 0x10);
	rmw8(REG(CLKGEN, 0x6A), 0x80, 0);
	put(REG(PM_RTC, 0x23), 6, 0, efuse_bit(0x42, 14) ? efuse(0x42, 13, 8) : 0x20);
	usb_trim();
	ephy_trim();
	v = efuse_bit(0x46, 10) ? efuse(0x46, 9, 8) : 0;
	put(REG(0x1538, 0x01), 2, 10, v);
	put(REG(0x153C, 0x01), 2, 10, v);
	rmw16(REG(UTMI0, 0x4D), 0x60, 0);
	rmw16(REG(UTMI0, 0x4D), 0, 0x20);
	put(REG(TZMISC, 0x10), 3, 4, 1);
	rmw16(REG(MIU_DIG, 0x7F), 0, 0x0800);
}

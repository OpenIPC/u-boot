/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"
#include "uart.h"

#define UART_TRIES	256

/* the synthesizer word for a CPU clock: 432 MHz * 16 * 2^19 / f, rounded up */
#define CPU_SYNTH	((uint32_t)((3623878656ull + CFG_CPU_MHZ - 1) / CFG_CPU_MHZ))

_Static_assert(CFG_CPU_MHZ == 1000 || CFG_CPU_MHZ == 1200, "CPU_MHZ is 1000 or 1200");

uint32_t fuse(unsigned int word)
{
	unsigned int reg = (word & 4 ? 0x16 - 8 : 0x04) + ((word & 7) << 1);
	uint32_t v;

	rmw16(REG(EFUSE, 0x03), 0x100, word & 8 ? 0x100 : 0);
	v = r16(REG(EFUSE, reg));
	v |= (uint32_t)r16(REG(EFUSE, reg + 1)) << 16;
	rmw16(REG(EFUSE, 0x03), 0x100, 0);
	return v;
}

int fuse_wide(void)
{
	unsigned int v = fuse(0) >> 19 & 3;

	return v == 0 || v == 3;
}

static unsigned int fuse_disabled(void)
{
	return fuse(0) >> 16 & 7;
}

static unsigned int fuse_region(void)
{
	return fuse(0) >> 21 & 3;
}

static void pads_nvr(unsigned int bond)
{
	if (bond == 0x1D) {
		rmw16(REG(PADTOP, 0x16), 0x30, 0);
		rmw16(REG(PADTOP, 0x17), 0x20, 0);
		rmw16(REG(PADTOP, 0x17), 0, 0x10);
	} else {
		rmw16(REG(PADTOP, 0x1A), 0x20, 0);
		rmw16(REG(PADTOP, 0x1A), 0, 0x10);
		rmw16(REG(CHIPTOP, 0x12), 0x33, 0);
		rmw16(REG(PM_SAR, 0x11), 0x3F, 0);
		rmw16(REG(PM_SAR, 0x11), 0x200, 0);
		rmw16(REG(PM_SAR, 0x12), 2, 0);
	}
}

void soc_pads_init(const struct board *b)
{
	int wide = b->line == LINE_NVR || fuse_wide();
	uint16_t v;

	if (b->line == LINE_NVR)
		pads_nvr(b->bond);
	if (b->line != LINE_XM) {
		v = r16(REG(CHIPTOP, 0x0F));
		w16(REG(CHIPTOP, 0x0F), wide || v > 3 ? 2 : 3);
	}
	rmw16(REG(0x1001, 0x17), 0, 1);
	if (b->line != LINE_XM) {
		rmw16(REG(CHIPTOP, 0x03), 0x70, 0x10);
		rmw16(REG(CHIPTOP, 0x08), 0x300, 0x100);
	}
	if (!wide || fuse_disabled() == 2)
		rmw16(REG(CHIPTOP, 0x3C), 0xFFC0, 0);
}

void soc_clocks_init(void)
{
	w8(REG(PM_CLKGEN, 0x3D), 0);
	delay_ticks(TICKS_100US);
	w8(REG(0x1030, 0x01) + 1, 0);
	delay_ticks(TICKS_1MS);
	w8(REG(CLKGEN, 0x01), 0x30);
	*(volatile uint32_t *)REG(WDT, 0x16) = 0x23;
	w8(REG(CLKGEN, 0x31), 0);
	rmw8(REG(PM_CLKGEN, 0x30), 0, 0x10);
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
	} else {
		post(0x0BF1);
	}
	w8(UART(UART_LCR), 3);
	rmw8(UART(UART_MCR), 0x10, 0);
	w8(UART(UART_FCR), 7);
	w16(REG(CHIPTOP, 0x53), 0x3012);
	rmw16(REG(PM_CLKGEN, 0x09), 0, 0x0800);
}

void soc_reset_cause(const struct board *b)
{
	int soft, dog = r16(REG(WDT, 0x02)) & 1;

	if (b->line == LINE_XM) {
		soft = r16(REG(0x0006, 0x01)) & 1;
	} else {
		soft = r16(REG(PM_STATUS, 0x00)) & 2;
		dog = dog && soft;
		if (dog)
			rmw16(REG(WDT, 0x02), 0, 1);
	}
	print(dog ? "Reset: watchdog\r\n" : soft ? "Reset: software\r\n" : "Reset: power-on\r\n");
}

static void utmi_init(uint16_t bank, uint16_t companion)
{
	w8x2(REG(bank, 0x04), 0x0C2F);
	w16(REG(bank, 0x04), 0x040F);
	w16(REG(bank, 0x00), 0x7F05);
	w8(REG(bank, 0x29), 0);
	w8(REG(companion, 0x00), 0x0A);
	w8(REG(companion, 0x00), 0x28);
	w16(REG(bank, 0x11), 0x2088);
	w16(REG(bank, 0x10), 0x8051);
	w16(REG(bank, 0x01), 0x2084);
	w16(REG(bank, 0x04), 0x0426);
	w16(REG(bank, 0x00), 0x6BC3);
	w8(REG(bank, 0x29), 0x3F);
	delay_ticks(TICKS_100US);
	w16(REG(bank, 0x00), 0x69C3);
	w8(REG(bank, 0x29), 0x3F);
	delay_ticks(TICKS_100US);
	w16(REG(bank, 0x00), 0x0001);
	w8(REG(bank, 0x29), 0);
	w16(REG(bank, 0x00), 0x7F03);
}

void soc_usb_init(void)
{
	if (!(r8(REG(0x141F, 0x00)) & 0x18))
		return;
	w8(REG(0x141F, 0x00), 0xC0);
	w8(REG(0x141F, 0x07), 0x11);
	w8(REG(0x1420, 0x00), 0xB0);
	delay_ticks(TICKS_100US);
	w8x2(REG(0x141F, 0x02), 0x0110);
	utmi_init(0x1421, 0x1423);
	utmi_init(0x1425, 0x1427);
	utmi_init(0x1429, 0x1431);
}

void soc_cpu_clock_init(void)
{
	w8x2(REG(CPUPLL, 0x12), 0x0088);
	w8(REG(CPUPLL, 0x11) + 1, 1);
	w8(REG(CPUPLL, 0x61), CPU_SYNTH >> 16);
	w8(REG(CPUPLL, 0x60) + 1, CPU_SYNTH >> 8 & 0xFF);
	w8(REG(CPUPLL, 0x60), CPU_SYNTH & 0xFF);
	w16(REG(CPUPLL, 0x50), CPU_SYNTH & 0xFFFF);
	w16(REG(CPUPLL, 0x51), CPU_SYNTH >> 16);
	w8(REG(CPUPLL, 0x62), 1);
	w8(REG(CPUPLL, 0x11) + 1, 0);
	delay_ticks(TICKS_100US);
}

void soc_clocks_switch(const struct board *b)
{
	w8(REG(CLKGEN, 0x17), 0x18);
	w8(REG(CLKGEN, 0x20), 0x04);
	w8(REG(CLKGEN, 0x01), 0x30);
	w8(REG(0x1020, 0x7C), 1);
	w8(REG(L3BRIDGE, 0x01), 0x84);
	w8(REG(CLKGEN, 0x31), 0);
	if (b->line == LINE_XM) {
		w16(REG(CLKGEN, 0x34), 0x0300);
		w16(REG(CLKGEN, 0x35), 0x1200);
	}
	w8(REG(CLKGEN, 0x61), 0x04);
	w8(REG(CLKGEN, 0x61), 0x15);
	w8(REG(CLKGEN, 0x60), 0x10);
	w8(REG(CLKGEN, 0x32), 0x10);
	rmw8(REG(CLKGEN, 0x32), 0, 0x20);
	w8(REG(PM_CLKGEN, 0x20) + 1, 0x10);
	rmw8(REG(PM_CLKGEN, 0x20) + 1, 0, 0x40);
	w16(REG(0x000F, 0x01), 0x1011);
	w8(REG(SOC_QSPI, 0x72), 1);
	w8(REG(PM_CLKGEN, 0x20), 0x80);
	w8x2(REG(CLKGEN, 0x71), 0x0003);
	if (CFG_AUTH || b->line == LINE_XM) {
		w8(REG(CLKGEN, 0x61), 0x04);
		w8(REG(CLKGEN, 0x61), 0x14);
	}
}

void soc_disabled_check(const struct board *b)
{
	unsigned int off = fuse_disabled();

	if (off == (fuse_wide() ? 3 : 2) || off == 5 || off == 6 ||
	    (b->line == LINE_NVR && off == 4) ||
	    (b->line != LINE_NVR && fuse_region() == 1))
		halt("part with disabled blocks");
}

static void venc_off(void)
{
	w8(REG(0x1133, 0x10), 0);
}

static void mipi_off(void)
{
	w16(REG(0x1515, 0x25), 0xFFFF);
}

void soc_disabled_off(const struct board *b)
{
	unsigned int off = fuse_disabled(), region = fuse_region();
	int nvr = b->line == LINE_NVR;

	if (!nvr && region != 0 && region != 3)
		return;
	if (!fuse_wide()) {
		if (off == 4 && !nvr)
			rmw16(REG(0x1137, 0x10), 0, 3);
		return;
	}
	if (off == 1) {
		venc_off();
		rmw8(REG(0x1133, 0x11), 0, 8);
	} else if (off == 2) {
		mipi_off();
	} else if (off == 4 && !nvr) {
		venc_off();
		if (b->line == LINE_SDK) {
			rmw16(REG(EMAC, 0x45), 0, 0x2000);
			rmw16(REG(EMAC, 0x48), 0x4000, 0);
		}
		mipi_off();
		rmw16(REG(0x1525, 0x00), 0x1000, 0);
		rmw16(REG(0x1527, 0x50), 0, 1);
		rmw16(REG(0x1526, 0x0C), 0, 0x100);
	}
}

void soc_publish_package(unsigned int bond)
{
	unsigned int region = fuse_region();

	w16(REG(MAILBOX, 0x0F), bond | fuse_disabled() << 8 | !fuse_wide() << 12 |
			       (region != 0 && region != 3) << 15);
}

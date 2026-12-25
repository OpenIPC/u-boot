/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"
#include "uart.h"

#define UART_TRIES	256

#define CPU_SYNTH	0x451EB8u

unsigned int package(void)
{
	unsigned int bond = r16(REG(CHIPTOP, 0x48)) & 0xF7;

	if (bond == PACKAGE_MCP) {
		rmw16(REG(PADTOP, 0x2C), 0, 8);
		rmw16(REG(PADTOP, 0x2C), 0, 4);
		if (r16(REG(PADTOP, 0x2C)) & 1)
			bond |= PACKAGE_SMALL;
	}
	return bond;
}

uint16_t fuse(unsigned int reg)
{
	return r16(REG(EFUSE, reg));
}

int fuse_wide(void)
{
	unsigned int v = fuse(0x41) >> 6 & 3;

	return v == 0 || v == 3;
}

unsigned int fuse_off(void)
{
	unsigned int v = fuse(0x52);

	if ((v & 3) != 3)
		return v;
	v = fuse(0x53);
	return (v & 3) == 3 ? 0 : v;
}

void soc_disabled_check(void)
{
	unsigned int v = fuse_off();

	if (v & 3 && v >> 7)
		halt("part with disabled blocks");
}

void soc_disabled_off(void)
{
	static const struct {
		uint8_t off, reg;
		uint16_t bank, set;
	} stops[] = {
		{ 0x04, 0x11, 0x1133, 0x0040 },
		{ 0x04, 0x33, MIU_DIG, 0x0800 },
		{ 0x08, 0x75, 0x001E, 0x0002 },
	};
	unsigned int off = fuse_off(), i;

	for (i = 0; i < ARRAY_SIZE(stops); i++)
		if (off & stops[i].off)
			rmw16(REG(stops[i].bank, stops[i].reg), 0, stops[i].set);
	if (off & 0x20) {
		w16(REG(0x1020, 0x11), 0xF0DF);
		w16(REG(0x1020, 0x10), 7);
	}
}

void soc_pads_init(void)
{
	static const uint8_t pads[] = { 0x07, 0x08 };
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(pads); i++) {
		rmw16(REG(PM_PAD, pads[i]), 0, 8);
		if (CFG_HW_REV & 1)
			rmw16(REG(PM_PAD, pads[i]), 0, 2);
		rmw16(REG(PM_PAD, pads[i]), 4, 0);
		if (!(CFG_HW_REV & 1))
			rmw16(REG(PM_PAD, pads[i]), 0, 2);
	}
	rmw16(REG(PM_PAD, 0x13), 0x20, r16(REG(0x001E, 0x01)) & 0x100 ? 0x20 : 0);
	if (fuse_wide())
		rmw16(REG(PM_SAR, 0x73), 0, 8);
	if (CFG_CPU_JTAG)
		rmw16(REG(PADTOP, 0x60), 0x180, 0x80);
	if (CFG_FAST_INIT && CFG_HW_REV == 1)
		rmw16(REG(0x1001, 0x17), 0, 1);
}

static void synth(uint16_t bank)
{
	w8x2(REG(bank, 0x12), 0x0088);
	w8(REG(bank, 0x11) + 1, 1);
	w8(REG(bank, 0x61), CPU_SYNTH >> 16);
	w8(REG(bank, 0x60) + 1, CPU_SYNTH >> 8 & 0xFF);
	w8(REG(bank, 0x60), CPU_SYNTH & 0xFF);
	w8(REG(bank, 0x62), 1);
	w8(REG(bank, 0x11) + 1, 0);
}

static void cpu_target(uint8_t reg, uint32_t v)
{
	w16(REG(CPUPLL, reg), v);
	w16(REG(CPUPLL, reg + 1), v >> 16);
}

void soc_clocks_init(void)
{
	w8(REG(0x111B, 0x09), 0);
	delay_ticks(TICKS_100US);
	w8(REG(0x1030, 0x01) + 1, 0);
	delay_ticks(CFG_FAST_INIT ? TICKS_250US : TICKS_1MS);
	w8(REG(CLKGEN, 0x20), 4);
	if (CFG_FAST_INIT < 2)
		rmw8(REG(CLKGEN, 0x17), 0x10, 0);
	w8(REG(CLKGEN, 0x17), 0x0C);
	rmw8(REG(CLKGEN, 0x17), 0, 0x10);
	w8(REG(CLKGEN, 0x01), 0x14);
	w8(REG(PM_CLKGEN, 0x20), 0x80);

	synth(CPUPLL);
	cpu_target(0x50, CPU_SYNTH);
	delay_ticks(TICKS_100US);
	cpu_target(0x52, CPU_SYNTH + 1);
	w16(REG(CPUPLL, 0x58), 1);
	w16(REG(CPUPLL, 0x55), 6);
	w16(REG(CPUPLL, 0x57), 8);
	rmw16(REG(CPUPLL, 0x59), 0, 0x1000);
	w16(REG(CPUPLL, 0x54), 0);
	w16(REG(CPUPLL, 0x54), 1);
	if (wait_bit(REG(CPUPLL, 0x5D), 1, 100 * TICKS_1MS))
		post(0x0BF2);
	w16(REG(CPUPLL, 0x54), 0);
	cpu_target(0x50, CPU_SYNTH + 1);
	if (CFG_FAST_INIT < 2)
		delay_ticks(TICKS_250US);
	w8(REG(0x1020, 0x7C), 1);
	rmw8(REG(PM_CLKGEN, 0x30), 0, 0x10);
}

static unsigned int uart_wait(uint32_t base)
{
	unsigned int i;

	for (i = 0; i < UART_TRIES; i++)
		if (r8(base + (UART_LSR << 3)) & 0x40)
			break;
	return i;
}

static void uart_setup(uint32_t base, uint8_t divisor, unsigned int i)
{
#define U(n)	(base + ((n) << 3))
	rmw16(REG(PM_CLKGEN, 0x09), 0x0800, 0);
	w16(REG(CHIPTOP, 0x53), 0x3210);
	rmw8(U(UART_SRR), 1, 0);
	rmw8(U(UART_SRR), 0, 1);
	w8(U(UART_IER), 0);
	rmw8(U(UART_MCR), 0, 0x10);
	while (i < UART_TRIES && r8(U(UART_USR)) & 1)
		i++;
	if (i < UART_TRIES) {
		rmw8(U(UART_LCR), 0, 0x80);
		w8(U(UART_THR), divisor);
		w8(U(UART_IER), 0);
		rmw8(U(UART_LCR), 0x80, 0);
	} else {
		post(0x0BF1);
	}
	w8(U(UART_LCR), 3);
	rmw8(U(UART_MCR), 0x10, 0);
	w8(U(UART_FCR), 7);
	w16(REG(CHIPTOP, 0x53), 0x3012);
	rmw16(REG(PM_CLKGEN, 0x09), 0, 0x0800);
#undef U
}

void uart_init(void)
{
	unsigned int tries;

	w8(REG(CLKGEN, 0x31), 0);
	tries = uart_wait(REG(UART0, 0));
	w8(REG(CLKGEN, 0x31), 0);
	uart_setup(REG(UART0, 0), 0x5E, tries);
	rmw16(REG(CLKGEN, 0x34), 0x000F, 0);
	rmw16(REG(CHIPTOP, 0x03), 0x0030, 0x0020);
	rmw16(REG(CHIPTOP, 0x53), 0x0FF0, 0x0100);

	w8(REG(CLKGEN, 0x31), 0);
	tries = uart_wait(REG(PM_UART, 0));
	w8(REG(PM_CLKGEN, 0x25), 8);
	w8(REG(PM_PAD, 0x53), 1);
	uart_setup(REG(PM_UART, 0), 0x3B, tries);
}

void soc_reset_cause(void)
{
	if (r16(REG(WDT, 0x02)) & 1)
		print("Reset: watchdog\r\n");
	else if (r16(REG(PM_WDT, 0x01)) & 1)
		print("Reset: software\r\n");
	else
		print("Reset: power-on\r\n");
}

void soc_bus_init(void)
{
	static const struct {
		uint8_t reg;
		uint16_t val;
	} pll[] = {
		{ 0x48, 0x8BA3 }, { 0x49, 0x002E }, { 0x40, 0x2201 }, { 0x41, 0x0420 },
		{ 0x42, 0x0043 }, { 0x43, 0x0002 }, { 0x44, 0x0500 }, { 0x4A, 0x0001 },
		{ 0x4B, 0x0000 },
	};
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(pll); i++)
		w8x2(REG(0x1033, pll[i].reg), pll[i].val);
	if (r8(REG(0x1420, 0x00)) & 0x18) {
		w8(REG(0x1420, 0x00), 0xC0);
		w8(REG(0x1420, 0x07), 0x11);
		delay_ticks(TICKS_100US);
	}
	if (CFG_HW_REV >= 2 && !CFG_FAST_INIT)
		w8x2(REG(0x1034, 0x03), 0x1FF7);
	if (CFG_HW_REV >= 3)
		w8x2(REG(0x1503, 0x59), 0x0180);
}

void soc_clocks_switch(void)
{
	if (CFG_FAST_INIT < 2)
		rmw8(REG(CLKGEN, 0x17), 0x10, 0);
	else
		synth(0x1035);
	w8(REG(CLKGEN, 0x17), 8);
	rmw8(REG(CLKGEN, 0x17), 0, 0x10);
	w8(REG(L3BRIDGE, 0x01), 0x84);
	if (!CFG_FAST_INIT)
		delay_ticks(TICKS_1MS);
	w8(REG(CLKGEN, 0x31), 0);
	w8(REG(CLKGEN, 0x61), 0x04);
	w8(REG(CLKGEN, 0x61), 0x15);
	w8(REG(CLKGEN, 0x60), 0x10);
	w8(REG(CLKGEN, 0x32), 0x0C);
	rmw8(REG(CLKGEN, 0x32), 0, 0x10);
	w8(REG(CLKGEN, 0x38), 0x10);
	rmw8(REG(CLKGEN, 0x38), 0, 0x20);
	if (CFG_HW_REV != 1 && CFG_FAST_INIT < 2) {
		w8(REG(PM_CLKGEN, 0x20) + 1, 0x1C);
		rmw8(REG(PM_CLKGEN, 0x20) + 1, 0, 0x20);
	}
	w8(REG(SOC_QSPI, 0x72), 1);
	w8(REG(CLKGEN, 0x64), 9);
	w8x2(REG(CLKGEN, 0x71), 0x0003);
	w8(REG(0x002A, 0x03), 0x38);
	w8(REG(0x002A, 0x0A), 3);
	w8(REG(CLKGEN, 0x61), 0x14);
	rmw8(REG(CLKGEN, 0x6A), 0x80, 0);
}

void soc_publish_package(unsigned int bond)
{
	static const struct {
		uint8_t type, fuse, code;
	} parts[] = {
		{ 0x90, 0x0D, 0x00 }, { 0x90, 0x6D, 0x01 },
		{ 0x91, 0x0D, 0x00 }, { 0x91, 0x6D, 0x01 }, { 0x91, 0x41, 0x02 },
		{ 0x91, 0x1D, 0x03 },
		{ 0xB7, 0x00, 0x00 },
		{ 0xF7, 0x1D, 0x00 }, { 0xF7, 0x0D, 0x01 },
	};
	unsigned int type = fuse_wide() << 7 | (bond & 0x7F) | (bond >> 1 & 0x40);
	unsigned int off = fuse(0x52), i, code = 0xFFFF;

	if ((off & 3) == 3)
		off = fuse(0x53);
	for (i = 0; i < ARRAY_SIZE(parts); i++)
		if (parts[i].type == type) {
			code = type << 8 | (parts[i].fuse == off ? parts[i].code : 0xFF);
			if (parts[i].fuse == off)
				break;
		}
	if (CFG_HW_REV >= 2 && !CFG_FAST_INIT)
		w16(REG(MAILBOX, 0x0F), code);
	w16(REG(CHIPTOP, 0x1F), 0);
	w16(REG(CHIPTOP, 0x6C), 2);
	w16(REG(CHIPTOP, 0x1F), 1);
	w16(REG(0x1131, 0x10), 0x10);
	w16(REG(CHIPTOP, 0x6C), 3);
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"
#include "uart.h"

#define UART_TRIES	256

#define FUSED_KNOWN	SET(0x0F1C, 0x0F18, 0, 0x0F1C)
#define FUSED_CLOCKS	0x0008
#define FUSED_131B	0x0100
#define FUSED_145A	0x0200
#define FUSED_143X	0x0400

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
	rmw16(REG(PM_CLKGEN, 0x09), 0, 0x0800);
	rmw16(REG(CLKGEN, 0x34), 0x000F, 0);
	rmw16(REG(CHIPTOP, 0x03), 0x0030, 0x0020);
	rmw16(REG(CHIPTOP, 0x53), 0x0FF0, 0x0100);
}

void soc_clocks_init(void)
{
	w8(REG(0x111B, 0x09), 0);
	delay_ticks(TICKS_100US);
	w8(REG(0x1030, 0x01) + 1, 0);
	delay_ticks(TICKS_1MS);
	post(0xB002);
	w8(REG(CLKGEN, 0x20), 4);
	rmw8(REG(CLKGEN, 0x17), 0x10, 0);
	w8(REG(CLKGEN, 0x17), 0x0C);
	rmw8(REG(CLKGEN, 0x17), 0, 0x10);
	w8(REG(CLKGEN, 0x01), 0x04);
	w8(REG(CLKGEN, 0x01), 0x24);
	w8(REG(PM_CLKGEN, 0x20), 0x80);
	if (CFG_DDR_SET == 2) {
		w8(REG(0x1001, 0x52), 1);
		w8(REG(0x1201, 0x52), 1);
		w8(REG(0x1001, 0x51), 0);
		w8(REG(0x1201, 0x51), 0);
	}
	w8(REG(0x1022, 0x3A) + 1, 0x80);
	post(0xB012);
}

uint32_t soc_disabled(void)
{
	unsigned int rule = r16(REG(EFUSE, 0x2E)) & 3, at = 0x26;

	if (rule == 3) {
		rule = r16(REG(EFUSE, 0x2F)) & 3;
		at = 0x2C;
	}
	if (rule != 1 && rule != 2)
		return 0;
	return r16(REG(EFUSE, at)) | (uint32_t)r16(REG(EFUSE, at + 1)) << 16;
}

void soc_disabled_check(void)
{
	if (soc_disabled() & ~(uint32_t)FUSED_KNOWN)
		halt("part with disabled blocks");
}

void soc_disabled_gate(void)
{
	uint32_t off = soc_disabled();
	unsigned int i;

	if (off & FUSED_CLOCKS) {
		w16(REG(0x1020, 0x11), 0xF0DF);
		w16(REG(0x1020, 0x10), 7);
	}
	if (off & FUSED_131B) {
		rmw16(REG(0x113A, 0x10), 0, 0x40);
		for (i = 0x10; i < 0x16; i++)
			w16(REG(0x131B, i), 0);
		rmw16(REG(0x131B, 0x23), 0, 4);
	}
	if (off & FUSED_145A) {
		w16(REG(0x1459, 0x04), 0);
		rmw16(REG(0x145A, 0x15), 0, 1);
	}
	if (off & FUSED_143X) {
		rmw16(REG(0x143A, 0x00), 0x1000, 0);
		rmw16(REG(0x143C, 0x50), 0, 1);
		rmw16(REG(0x143B, 0x0C), 0, 0x100);
	}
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

void soc_pads_init(unsigned int bond)
{
#if CFG_DDR_SET == 2
	static const uint8_t pads[] = { 0x0C, 0x08 };
#elif CFG_DDR_SET == 3
	static const uint8_t pads[] = { 0x04, 0x05 };
#else
	static const uint8_t pads[] = { 0x06, 0x04, 0x07, 0x05 };
#endif
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(pads); i++) {
		rmw16(REG(PM_PADS, pads[i]), 0, 8);
		rmw16(REG(PM_PADS, pads[i]), 4, 0);
		rmw16(REG(PM_PADS, pads[i]), 0, 2);
	}
	if (SET(0, 1, 1, 0))
		rmw16(REG(0x103C, 0x60), 0x0380, bond == BOND_EXTERNAL ? 0x0180 : 0x0080);
	if (CFG_DDR_SET != 2)
		rmw16(REG(0x1001, 0x17), 0, 1);
}

static void arm_pll(unsigned int bank)
{
	w8x2(REG(bank, 0x12), 0x0088);
	w8(REG(bank, 0x11) + 1, 1);
	w8(REG(bank, 0x61), 0x45);
	w8(REG(bank, 0x60) + 1, 0x1E);
	w8(REG(bank, 0x60), 0xB8);
	w8(REG(bank, 0x62), 1);
	w8(REG(bank, 0x11) + 1, 0);
}

void soc_cpu_clock_init(void)
{
	arm_pll(CPUPLL);
	w16(REG(CPUPLL, 0x50), 0x1EB8);
	w16(REG(CPUPLL, 0x51), 0x45);
	delay_ticks(TICKS_100US);
	w16(REG(CPUPLL, 0x52), 0x1EB9);
	w16(REG(CPUPLL, 0x53), 0x45);
	w16(REG(CPUPLL, 0x58), 1);
	w16(REG(CPUPLL, 0x55), 6);
	w16(REG(CPUPLL, 0x57), 8);
	rmw16(REG(CPUPLL, 0x59), 0, 0x1000);
	w16(REG(CPUPLL, 0x54), 0);
	w16(REG(CPUPLL, 0x54), 1);
	while (!(r16(REG(CPUPLL, 0x5D)) & 1))
		;
	w16(REG(CPUPLL, 0x54), 0);
	w16(REG(CPUPLL, 0x50), 0x1EB9);
	w16(REG(CPUPLL, 0x51), 0x45);
	delay_ticks(TICKS_250US);
	w8(REG(0x1020, 0x7C), 1);
	rmw8(REG(PM_CLKGEN, 0x30), 0, 0x10);
	w8(REG(CLKGEN, 0x31), 0);
}

void soc_synths_init(void)
{
	static const struct {
		uint8_t reg;
		uint16_t val;
	} synth[] = {
		{ 0x48, 0x8BA3 }, { 0x49, 0x002E }, { 0x40, 0x2201 }, { 0x41, 0x0420 },
		{ 0x42, 0x0043 }, { 0x43, 0x0002 }, { 0x44, 0x0500 }, { 0x4A, 0x0001 },
		{ 0x4B, 0x0000 },
	};
	unsigned int i, bank;

	for (bank = 0x1033; bank <= 0x1037; bank += 4)
		for (i = 0; i < ARRAY_SIZE(synth); i++)
			w8x2(REG(bank, synth[i].reg), synth[i].val);
	if (r8(REG(0x1420, 0x00)) & 0x18) {
		w8(REG(0x1420, 0x00), 0xC0);
		w8(REG(0x1420, 0x07), 0x11);
		delay_ticks(TICKS_100US);
	}
	w8x2(REG(0x1039, 0x00), 0x7627);
	w8(REG(0x1039, 0x01), 0x42);
	w8(REG(0x1039, 0x33), 0);
	w8(REG(0x1039, 0x34), 2);
	w8(REG(0x1039, 0x37), 0);
	w8(REG(0x1039, 0x36), 0);
}

void soc_bus_init(void)
{
	static const struct {
		uint16_t bank;
		uint8_t reg;
		uint16_t val;
	} arbiter[] = {
		{ MIU_DIG, 0x20, 0x801D }, { MIU_DIG, 0x21, 0x1008 },
		{ MIU_DIG, 0x30, 0x801D }, { MIU_DIG, 0x31, 0x2010 },
		{ MIU_DIG, 0x40, 0x801D }, { MIU_DIG, 0x41, 0x4020 },
		{ MIU_DIG, 0x50, 0x801D }, { MIU_DIG, 0x51, 0x2010 },
		{ MIU_DIG, 0x4C, 0xFFFC },
		{ MIU_DIG2, 0x32, 0 }, { MIU_DIG2, 0x33, 0 },
		{ MIU_DIG2, 0x36, 0 }, { MIU_DIG2, 0x37, 0 },
		{ MIU_DIG2, 0x3A, 0 }, { MIU_DIG2, 0x3B, 0 },
		{ MIU_DIG2, 0x3E, 0 }, { MIU_DIG2, 0x3F, 0 },
		{ MIU_DIG2, 0x4F, SET(0x2C, 0x2C, 0x34, 0x2C) },
		{ MIU_ANA2, 0x70, 0x0301 }, { MIU_ANA2, 0x7A, 0x8054 },
		{ MIU_ANA2, 0x71, 0x007E }, { MIU_ANA2, 0x75, 0x8008 },
		{ MIU_ANA2, 0x76, 0x0402 }, { MIU_ANA2, 0x77, 0x0204 },
		{ MIU_ANA2, 0x7C, 0xFFCD },
		{ MIU_DIG, 0x7F, 0x9000 },
	};
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(arbiter); i++)
		w16(REG(arbiter[i].bank, arbiter[i].reg), arbiter[i].val);
	arm_pll(SECONDPLL);
}

void soc_clocks_switch(void)
{
	rmw8(REG(CLKGEN, 0x17), 0x10, 0);
	w8(REG(CLKGEN, 0x17), 8);
	rmw8(REG(CLKGEN, 0x17), 0, 0x10);
	w8(REG(0x1022, 0x01), 0x84);
	delay_ticks(TICKS_1MS);
	w8(REG(CLKGEN, 0x31), 0);
	w8(REG(CLKGEN, 0x61), 4);
	w8(REG(CLKGEN, 0x61), 0x15);
	w8(REG(CLKGEN, 0x60), 0x10);
	w8(REG(CLKGEN, 0x32), SET(0x0C, 0x0C, 0x0E, 0x0C));
	rmw8(REG(CLKGEN, 0x32), 0, 0x10);
	w8(REG(PM_CLKGEN, 0x20) + 1, 0x14);
	rmw8(REG(PM_CLKGEN, 0x20) + 1, 0, 0x20);
	w8(REG(0x100E, 0x72), 1);
	w8(REG(CLKGEN, 0x64), 9);
	w8x2(REG(CLKGEN, 0x71), 3);
	w8(REG(0x002A, 0x03), 0x38);
	w8(REG(0x002A, 0x0A), 3);
	w8(REG(CLKGEN, 0x61), 0x14);
	rmw8(REG(CLKGEN, 0x6A), 0x80, 0);
}

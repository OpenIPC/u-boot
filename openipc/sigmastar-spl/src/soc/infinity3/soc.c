/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"
#include "uart.h"

#define UART_TRIES	256

uint32_t efuse(unsigned int reg, unsigned int hi, unsigned int lo)
{
	return r16(REG(EFUSE, reg)) >> lo & ((1u << (hi - lo + 1)) - 1);
}

void uart_init(void)
{
	unsigned int i;

	w8(REG(CLKGEN, 0x31), 0);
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
}

void soc_pads_init(void)
{
	if (CFG_DDR_SET == 3)
		w16(REG(PM_USB_CTRL, 0x08), 0x10);
	rmw16(REG(CHIPTOP, 0x0F), 3, 2);
	w16(REG(CHIPTOP, 0x38), 0xFFFF);
	w16(REG(CHIPTOP, 0x39), 3);
	w16(REG(CHIPTOP, 0x3A), 0xFFFF);
	w16(REG(CHIPTOP, 0x3B), 3);
	w16(REG(CHIPTOP, 0x3C), 0);
	w16(REG(CHIPTOP, 0x3D), 0);
}

/* The SD pads idle and driven low, the card's power off */
void soc_sd_idle(void)
{
	unsigned int i;

	rmw16(REG(CHIPTOP, 0x50), 0x8000, 0);
	rmw16(REG(PM_CLKGEN, 0x28), 0, 0x4000);
	rmw16(REG(PM_USB_CTRL, 0x47), 0, 1);
	rmw16(REG(CHIPTOP, 0x32), 0x1F3F, 0);
	for (i = 0; i < 6; i++) {
		rmw16(REG(PADTOP, 0x50 + i), 0x20, 0);
		rmw16(REG(PADTOP, 0x50 + i), 0x10, 0);
	}
	rmw16(REG(PADTOP, 0x17), 0x20, 0x10);
	rmw16(REG(CHIPTOP, 0x08), 0x0008, 0x0100);
}

void soc_clocks_init(void)
{
	w8(REG(PM_CLKGEN, 0x3D), 0);
	delay_ticks(TICKS_100US);
	w8(REG(0x1030, 0x01) + 1, 0);
	delay_ticks(TICKS_1MS);
	rmw8(REG(PM_CLKGEN, 0x30), 0, 0x10);
}

void soc_reset_cause(void)
{
	if (!(r16(REG(PM_RESET, 0x00)) & 2)) {
		print("Reset: power-on\r\n");
	} else if (r16(REG(WDT, 0x02)) & 1) {
		print("Reset: watchdog\r\n");
		rmw16(REG(WDT, 0x02), 0, 1);
	} else {
		print("Reset: software\r\n");
	}
}

void soc_arbiter_init(void)
{
	static const struct {
		uint32_t at;
		uint16_t select, limit;
	} groups[] = {
		{ REG(MIU_DIG, 0x20), 0x8015, 0x2008 },
		{ REG(MIU_DIG, 0x30), 0x801D, CFG_DDR_SET == 3 ? 0x2008 : 0x3010 },
		{ REG(MIU_DIG, 0x40), 0x8015, 0x2008 },
		{ REG(MIU_DIG, 0x50), 0x8015, 0x2008 },
	};
	static const uint16_t order[] = { 0x3210, 0x7654, 0xBA98, 0xFEDC };
	static const struct {
		uint32_t at;
		uint16_t val;
	} rest[] = {
		{ REG(MIU_ANA2, 0x70), 0x0002 }, { REG(MIU_ANA2, 0x71), 0x001E },
		{ REG(MIU_ANA2, 0x74), 0x0018 }, { REG(MIU_ANA2, 0x75), 0x4008 },
		{ REG(MIU_ANA2, 0x76), 0x0202 }, { REG(MIU_ANA2, 0x7C), 0xFFCD },
		{ REG(MIU_DIG, 0x7F), 0x81D2 }, { REG(MIU_DIG, 0x29), 0x0000 },
	};
	unsigned int i, j;

	for (i = 0; i < ARRAY_SIZE(groups); i++) {
		w8x2(groups[i].at, groups[i].select);
		w8x2(groups[i].at + (1 << 2), groups[i].limit);
		w8x2(groups[i].at + (2 << 2), 0x0400);
		w8x2(groups[i].at + (4 << 2), 0xFFFF);
		for (j = 0; j < ARRAY_SIZE(order); j++)
			w8x2(groups[i].at + ((5 + j) << 2), order[j]);
		if (!i)
			w8(REG(MIU_DIG, 0x2E) + 1, 0);
	}
	for (i = 0; i < ARRAY_SIZE(rest); i++)
		w8x2(rest[i].at, rest[i].val);
}

void soc_bus_init(void)
{
	if (DDR_SET_OLD)
		return;
	if (CFG_DDR_SET == 0)
		rmw16(REG(MIU_DIG, 0x6F), 0, 2);
	w16(REG(MIU_DIG, 0x60), 0);
	rmw16(REG(MIU_DIG, 0x68), 0, 0);
	w16(REG(MIU_DIG, 0x61), 0xFF);
	rmw16(REG(MIU_DIG, 0x68), 0, 0);
	if (CFG_DDR_SET == 4) {
		w8(REG(MIU_DIG, 0x17), 0x03);
		w16(REG(MIU_DIG, 0x10), 0x01);
		rmw16(REG(MIU_DIG, 0x69), 0, 0x0101);
		return;
	}
	w8x2(REG(MIU_DIG, 0x17), 0x0F70);
	w8(REG(MIU_DIG, 0x18), 0x09);
	if (CFG_DDR_SET == 0) {
		w8(REG(MIU_DIG, 0x18) + 1, 0x1F);
		w8x2(REG(MIU_DIG, 0x19), 0x081E);
		w8x2(REG(MIU_DIG, 0x1A), 0x0C26);
		w16(REG(MIU_DIG, 0x10), 0xFF);
	} else {
		w16(REG(MIU_DIG, 0x10), 0x07);
	}
	rmw16(REG(MIU_DIG, 0x69), 0, 1);
}

void soc_utmi_init(void)
{
	static const uint16_t phys[] = { UTMI0, UTMI1 };
	unsigned int i;

	rmw16(REG(0x1420, 0x00), 0x1000, 0);
	w8(REG(0x1420, 0x00), 0xC0);
	w8(REG(0x1420, 0x07), 1);
	w16(REG(0x1420, 0x02), 0x0110);
	for (i = 0; i < ARRAY_SIZE(phys); i++) {
		w16(REG(phys[i], 0x04), 0x040F);
		w16(REG(phys[i], 0x00), 0x7F05);
	}
	for (i = 0; i < ARRAY_SIZE(phys); i++) {
		uint32_t usbc = REG(phys[i] + (i ? 8 : 2), 0x00);

		w8(usbc, 0x0A);
		w8(usbc, 0x28);
		w16(REG(phys[i], 0x11), 0x2088);
		w16(REG(phys[i], 0x10), 0x8051);
		w16(REG(phys[i], 0x01), 0x2084);
		w16(REG(phys[i], 0x04), 0x0426);
		w16(REG(phys[i], 0x00), 0x6BC3);
		delay_ticks(TICKS_100US);
		w16(REG(phys[i], 0x00), 0x69C3);
		delay_ticks(TICKS_100US);
		w16(REG(phys[i], 0x00), 0x0001);
	}
	for (i = 0; i < ARRAY_SIZE(phys); i++)
		w16(REG(phys[i], 0x00), 0x7F03);
}

void soc_cpu_clock_init(void)
{
	w8(REG(0x1030, 0x01) + 1, 0);
	w8x2(REG(CPUPLL, 0x60), 0x1EB9);
	w8(REG(CPUPLL, 0x61), 0x45);
	w8x2(REG(CPUPLL, 0x62), 1);
	w8(REG(CPUPLL, 0x11) + 1, 0);
	w8(REG(CPUPLL, 0x12), 0x88);
	delay_ticks(TICKS_100US);
	w8(REG(0x1020, 0x7C), 1);
	w8x2(REG(L3BRIDGE, 0x01), 0x0484);
	w16(REG(CPUPLL, 0x50), 0x1EB9);
	w16(REG(CPUPLL, 0x51), 0x45);
}

void soc_clocks_switch(void)
{
	w8x2(REG(CLKGEN, 0x01), 0x10);
	w8x2(REG(CLKGEN, 0x19), 0);
	w8x2(REG(PM_CLKGEN, 0x20), 0x80);
	w8(REG(CLKGEN, 0x61), 4);
	w8(REG(CLKGEN, 0x61), 0x14);
	w8(REG(CLKGEN, 0x60), 0x10);
	w8(REG(CLKGEN, 0x32), 4);
	w8(REG(CLKGEN, 0x32), 0x14);
	w8(REG(PM_CLKGEN, 0x20) + 1, 0x10);
	rmw8(REG(PM_CLKGEN, 0x20) + 1, 0, 0x40);
	w8(REG(SOC_QSPI, 0x72), 1);
}

void soc_analog_trim(void)
{
	uint16_t v;

	if (efuse(0x08, 4, 4)) {
		v = efuse(0x08, 3, 0) << 5;
		rmw16(REG(UTMI0, 0x14), 0x01E0, v);
		rmw16(REG(UTMI1, 0x14), 0x01E0, v);
	}
	if (efuse(0x09, 10, 10))
		rmw16(REG(PM_CLKGEN, 0x64), 0x007E, efuse(0x08, 13, 8) << 1);
	if (efuse(0x0B, 4, 4)) {
		rmw16(REG(SAR, 0x30), 0, 0x0004);
		rmw16(REG(SAR, 0x34), 0, 0x8000);
		rmw16(REG(SAR, 0x34), 0x03E0, efuse(0x0A, 4, 0) << 5);
		rmw16(REG(SAR, 0x34), 0x001F, efuse(0x0A, 9, 5));
		rmw16(REG(SAR, 0x30), 0x0780, efuse(0x0A, 13, 10) << 7);
		rmw16(REG(SAR, 0x34), 0x3C00, efuse(0x0B, 3, 0) << 10);
	}
	if (efuse(0x08, 7, 7))
		rmw16(REG(0x1202, 0x01), 0x0C00, efuse(0x08, 6, 5) << 10);
}

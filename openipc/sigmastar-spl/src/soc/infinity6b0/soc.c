/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "soc_priv.h"
#include "uart.h"

#define UART_TRIES	255
#define USB_ACTIVE	0x18

void settings_write(const struct setting *s, unsigned int count)
{
	for (; count--; s++) {
		uint32_t a = REG(s->bank, s->reg);

		if (s->how == WORD)
			w16(a, s->v);
		if (s->how == LOW || s->how == BYTES)
			w8(a, s->v);
		if (s->how == HIGH)
			w8(a + 1, s->v);
		if (s->how == BYTES)
			w8(a + 1, s->v >> 8);
	}
}

const struct ddr_board *board_find(unsigned int bond)
{
	unsigned int i;

	for (i = 0; i < board_count; i++)
		if (boards[i].bond == bond)
			return &boards[i];
	return 0;
}

void uart_init(void)
{
	unsigned int tries;

	w8(REG(CLKGEN, 0x31), 0);
	for (tries = 0; tries < UART_TRIES; tries++)
		if (r8(UART(UART_LSR)) & 0x40)
			break;
	w8(REG(CLKGEN, 0x31), 0);
	rmw16(REG(PM_CLKGEN, 0x09), 0x0800, 0);
	w16(REG(CHIPTOP, 0x53), 0x3210);
	rmw8(UART(UART_SRR), 1, 0);
	rmw8(UART(UART_SRR), 0, 1);
	w8(UART(UART_IER), 0);
	rmw8(UART(UART_MCR), 0, 0x10);
	while (r8(UART(UART_USR)) & 1 && tries < UART_TRIES)
		tries++;
	if (tries < UART_TRIES) {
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
	rmw16(REG(CLKGEN, 0x34), 0x000F, 0);
	rmw16(REG(CHIPTOP, 0x03), 0x0030, 0x0020);
	rmw16(REG(CHIPTOP, 0x53), 0x0FF0, 0x0100);
}

void soc_voltage(const struct ddr_board *b, unsigned int level)
{
	if (b->pads == PADS_SAR) {
		rmw16(REG(CHIPTOP, 0x12), 0x0033, 0);
		rmw16(REG(PM_SAR, 0x11), 0x003F, 0);
		rmw16(REG(PM_SAR, 0x11), 0x0800, 0);
		rmw16(REG(PM_SAR, 0x12), 0x0008, level == 3 ? 0x0008 : 0);
	} else {
		rmw16(REG(PM_CLKGEN, 0x28), 0x0300, 0);
		rmw16(REG(PM_USB_CTRL, 0x07), 1, 0);
		rmw16(REG(PM_USB_CTRL, 0x07), 0, 2);
		rmw16(REG(PM_USB_CTRL, 0x08), 1, 0);
		rmw16(REG(PM_USB_CTRL, 0x08), 2, level == 3 ? 2 : 0);
	}
}

void soc_pads_init(void)
{
	static const struct setting pads[] = {
		{ CHIPTOP, 0x38, WORD, 0xFFFF }, { CHIPTOP, 0x39, WORD, 3 },
		{ CHIPTOP, 0x3A, WORD, 0xFFFF }, { CHIPTOP, 0x3B, WORD, 3 },
		{ CHIPTOP, 0x3C, WORD, 0 }, { CHIPTOP, 0x3D, WORD, 0 },
		{ CHIPTOP, 0x24, WORD, 3 }, { CHIPTOP, 0x25, WORD, 3 },
		{ CHIPTOP, 0x26, WORD, 3 }, { CHIPTOP, 0x09, WORD, 0x11 },
		{ PM_CLKGEN, 0x3D, LOW, 0 },
	};

	rmw16(REG(CHIPTOP, 0x0F), 3, 2);
	SETTINGS(pads);
	delay_ticks(TICKS_100US);
	w8(REG(0x1030, 0x01) + 1, 0);
	delay_ticks(TICKS_1MS);
}

void soc_cpu_clock_init(void)
{
	static const struct setting pll[] = {
		{ CPUPLL, 0x12, BYTES, 0x0088 }, { CPUPLL, 0x11, HIGH, 1 },
		{ CPUPLL, 0x61, LOW, 0x45 }, { CPUPLL, 0x60, HIGH, 0x1E },
		{ CPUPLL, 0x60, LOW, 0xB8 }, { CPUPLL, 0x62, LOW, 1 },
		{ CPUPLL, 0x11, HIGH, 0 },
		{ CPUPLL, 0x50, WORD, 0x1EB8 }, { CPUPLL, 0x51, WORD, 0x45 },
	};
	static const struct setting slide[] = {
		{ CPUPLL, 0x52, WORD, 0x1EB9 }, { CPUPLL, 0x53, WORD, 0x45 },
		{ CPUPLL, 0x58, WORD, 1 }, { CPUPLL, 0x55, WORD, 6 },
		{ CPUPLL, 0x57, WORD, 8 },
	};

	SETTINGS(pll);
	delay_ticks(TICKS_100US);
	SETTINGS(slide);
	rmw16(REG(CPUPLL, 0x59), 0, 0x1000);
	w16(REG(CPUPLL, 0x54), 0);
	w16(REG(CPUPLL, 0x54), 1);
	while (!(r16(REG(CPUPLL, 0x5D)) & 1))
		;
	w16(REG(CPUPLL, 0x54), 0);
	w16(REG(CPUPLL, 0x50), 0x1EB9);
	w16(REG(CPUPLL, 0x51), 0x45);
}

static void reset_cause(void)
{
	if (r16(REG(WDT, 0x02)) & 1)
		print("watchdog reset\r\n");
	else if (r16(REG(PM_WDT_RST, 0x01)) & 1)
		print("software reset\r\n");
	else
		print("power-on reset\r\n");
}

void soc_console_start(unsigned int bond, const struct ddr_board *b)
{
	uart_init();
	print("\r\nopenipl " SOC_NAME ", package ");
	print_hex(bond, 2);
	print("\r\n");
	if (!b)
		halt("unknown package");
	if (CFG_RESET_CAUSE)
		reset_cause();
}

void soc_analog_init(void)
{
	static const struct setting ana[] = {
		{ 0x1033, 0x48, BYTES, 0x8BA3 }, { 0x1033, 0x49, BYTES, 0x002E },
		{ 0x1033, 0x40, BYTES, 0x2201 }, { 0x1033, 0x41, BYTES, 0x0420 },
		{ 0x1033, 0x42, BYTES, 0x0043 }, { 0x1033, 0x43, BYTES, 0x0002 },
		{ 0x1033, 0x4A, BYTES, 0x0001 }, { 0x1033, 0x4B, BYTES, 0x0000 },
	};

	SETTINGS(ana);
}

/* the boot ROM leaves the USB device running after a USB download */
void soc_usb_stop(void)
{
	static const struct setting stop[] = {
		{ USBC, 0x02, BYTES, 0x0110 }, { UTMI, 0x04, BYTES, 0x0C2F },
		{ UTMI, 0x04, WORD, 0x040F }, { UTMI, 0x00, WORD, 0x7F05 },
		{ UTMI, 0x29, LOW, 0 }, { 0x1423, 0x00, LOW, 0x0A },
		{ 0x1423, 0x00, LOW, 0x28 }, { UTMI, 0x11, WORD, 0x2088 },
		{ UTMI, 0x10, WORD, 0x8051 }, { UTMI, 0x01, WORD, 0x2084 },
		{ UTMI, 0x04, WORD, 0x0426 }, { UTMI, 0x00, WORD, 0x6BC3 },
		{ UTMI, 0x29, LOW, 0x3F },
	};

	if (!(r8(REG(USBC, 0x00)) & USB_ACTIVE))
		return;
	w8(REG(USBC, 0x00), 0xC0);
	w8(REG(USBC, 0x07), SOC_UTMI_WIDE ? 0x11 : 0x01);
	delay_ticks(TICKS_100US);
	SETTINGS(stop);
	delay_ticks(TICKS_100US);
	w16(REG(UTMI, 0x00), 0x69C3);
	w8(REG(UTMI, 0x29), 0x3F);
	delay_ticks(TICKS_100US);
	w16(REG(UTMI, 0x00), 0x0001);
	w8(REG(UTMI, 0x29), 0);
	w16(REG(UTMI, 0x00), 0x7F03);
}

static uint16_t fuse(unsigned int reg, unsigned int hi, unsigned int lo)
{
	return r16(REG(EFUSE, reg)) >> lo & ((1u << (hi - lo + 1)) - 1);
}

static int one_or_two(uint16_t v)
{
	return v == 1 || v == 2;
}

void soc_analog_trim(void)
{
	uint16_t v;

	if (fuse(0x08, 4, 4)) {
		v = fuse(0x08, 7, 0);
		rmw16(REG(UTMI, 0x14), 0x01E0, (v & 0xF) << 5);
		if (SOC_UTMI_WIDE) {
			rmw16(REG(UTMI, 0x16), 0x9000, (v >> 4 & 1) << 15);
			rmw16(REG(UTMI, 0x17), 0x0007, v >> 5);
		}
	}
	if (fuse(0x09, 10, 10)) {
		rmw16(REG(PM_CLKGEN, 0x64), 0, 1);
		rmw16(REG(PM_CLKGEN, 0x64), 0x007E, fuse(0x08, 13, 8) << 1);
	}
	if (fuse(0x0B, 4, 4)) {
		rmw16(REG(EMAC, 0x30), 0, 0x0004);
		rmw16(REG(EMAC, 0x34), 0, 0x8000);
		rmw16(REG(EMAC, 0x42), 0x001F, fuse(0x0A, 4, 0));
		rmw16(REG(EMAC, 0x42), 0x1F00, fuse(0x0A, 9, 5) << 8);
		rmw16(REG(EMAC, 0x30), 0x0780, fuse(0x0A, 13, 10) << 7);
		rmw16(REG(EMAC, 0x40), 0x000F, fuse(0x0B, 3, 0));
		rmw16(REG(0x0031, 0x2E), 0, 0x0001);
	}
	if (fuse(0x09, 11, 11))
		rmw16(REG(0x1202, 0x01), 0x0C00, fuse(0x08, 15, 14) << 10);
	if (one_or_two(fuse(0x05, 2, 1))) {
		rmw16(REG(0x1132, 0x02), 0, 0x0100);
		rmw16(REG(EMAC, 0x45), 0, 0x2000);
		rmw16(REG(EMAC, 0x48), 0x4000, 0);
		rmw16(REG(EMAC, 0x48), 0x3000, 0x2000);
	}
}

void soc_disabled_check(void)
{
	if (one_or_two(fuse(SOC_HALT_FUSE, SOC_HALT_BIT + 1, SOC_HALT_BIT)))
		halt("part with disabled blocks");
}

static void publish_package(unsigned int bond)
{
	uint16_t v = (bond & 0x1B) << 11;

	if (one_or_two(fuse(0x04, 13, 12)))
		v |= 0x0100;
	if (one_or_two(fuse(0x05, 2, 1)))
		v |= 0x0200;
	w16(REG(MAILBOX, 0x10), v);
}

uint32_t soc_dram_start(unsigned int bond)
{
	uint32_t size;

	ddr_open();
	size = ddr_size();
	if (!size)
		halt("no DRAM");
	print_hex(size >> 20, 3);
	print("h MiB\r\n");
	if (CFG_BIST) {
		if (ddr_bist(size))
			halt("BIST failed");
		print("BIST OK\r\n");
	}
	publish_package(bond);
	return size;
}

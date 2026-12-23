/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

static void bus_gate(uint8_t source)
{
	rmw8(REG(CLKGEN, 0x17), 0x10, 0);
	w8(REG(CLKGEN, 0x17), source);
	rmw8(REG(CLKGEN, 0x17), 0, 0x10);
}

static void clocks_start(void)
{
	w8(REG(CLKGEN, 0x20), 4);
	bus_gate(0x0C);
	w8(REG(CLKGEN, 0x01), 0x10);
	w8(REG(PM_CLKGEN, 0x20), 0x80);
	soc_cpu_clock_init();
	w8(REG(0x1020, 0x7C), 1);
	rmw8(REG(PM_CLKGEN, 0x30), 0, 0x10);
}

static void clocks_switch(void)
{
	static const struct setting late[] = {
		{ CLKGEN, 0x64, LOW, 9 }, { CLKGEN, 0x71, BYTES, 0 },
		{ 0x002A, 0x03, LOW, 0x38 }, { 0x002A, 0x0A, LOW, 3 },
		{ CLKGEN, 0x61, LOW, 0x14 },
	};

	bus_gate(0x08);
	w8(REG(L3BRIDGE, 0x01), 0x84);
	delay_ticks(TICKS_1MS);
	w8(REG(CLKGEN, 0x31), 0);
	w8(REG(CLKGEN, 0x61), 0x04);
	w8(REG(CLKGEN, 0x61), 0x15);
	w8(REG(CLKGEN, 0x60), 0x10);
	w8(REG(CLKGEN, 0x32), 0x04);
	rmw8(REG(CLKGEN, 0x32), 0, 0x10);
	soc_flash_clock();
	w8(REG(SOC_QSPI, 0x72), 1);
	SETTINGS(late);
}

uint32_t soc_init(void)
{
	unsigned int bond = r16(REG(CHIPTOP, 0x48)) & 0xFF;
	const struct ddr_board *b = board_find(bond);
	int back;

	times_init();
	stamp(ticks() / 12, "IPL+");
	if (b)
		soc_voltage(b, 4);
	soc_pads_init();
	clocks_start();
	soc_console_start(bond, b);
	back = CFG_RESUME && resume_wanted();
	soc_analog_init();
	soc_usb_stop();
	stamp(0, "MIU+");
	ddr_init(b);
	ddr_efuse_trim();
	stamp(0, "MIU-");
	miupll_init(b->type->synth);
	soc_voltage(b, b->type->level);
	settings_write(arbiter, arbiter_count);
	clocks_switch();
	soc_analog_trim();
	rmw16(REG(EFUSE, 0x03), 0x0100, 0);
	if (CFG_DISABLED_HALT)
		soc_disabled_check();
	if (back)
		resume();
	return soc_dram_start(bond);
}

void soc_before_load(void)
{
}

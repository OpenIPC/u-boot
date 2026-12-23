/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "../infinity6b0/soc_priv.h"

/* wait after the switch to the PLLs: 100 ms in the SDK's IPL, 1 in two later ones */
#ifndef CFG_CLOCK_WAIT_MS
#define CFG_CLOCK_WAIT_MS	100
#endif

static void clocks_switch(void)
{
	static const struct setting run[] = {
		{ CLKGEN, 0x17, LOW, 0x18 }, { CLKGEN, 0x20, LOW, 0x04 },
		{ CLKGEN, 0x01, LOW, 0x10 }, { 0x1020, 0x7C, LOW, 1 },
		{ L3BRIDGE, 0x01, LOW, 0x84 },
	};
	static const struct setting late[] = {
		{ SOC_QSPI, 0x72, LOW, 1 }, { PM_CLKGEN, 0x20, LOW, 0x80 },
		{ CLKGEN, 0x64, LOW, 9 }, { CLKGEN, 0x71, BYTES, 3 },
		{ 0x002A, 0x03, LOW, 0x38 }, { 0x002A, 0x0A, LOW, 3 },
		{ CLKGEN, 0x61, LOW, 0x14 },
	};

	soc_cpu_clock_init();
	SETTINGS(run);
	delay_ticks(CFG_CLOCK_WAIT_MS * TICKS_1MS);
	w8(REG(CLKGEN, 0x31), 0);
	w8(REG(CLKGEN, 0x61), 0x04);
	w8(REG(CLKGEN, 0x61), 0x15);
	w8(REG(CLKGEN, 0x60), 0x10);
	soc_flash_clock();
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
		soc_voltage(b, b->type->level);
	soc_pads_init();
	rmw8(REG(PM_CLKGEN, 0x30), 0, 0x10);
	soc_console_start(bond, b);
	back = CFG_RESUME && resume_wanted();
	soc_analog_init();
	stamp(0, "MIU+");
	miupll_init(b->type->synth);
	ddr_init(b);
	ddr_efuse_trim();
	stamp(0, "MIU-");
	settings_write(arbiter, arbiter_count);
	soc_usb_stop();
	clocks_switch();
	soc_analog_trim();
	if (CFG_DISABLED_HALT)
		soc_disabled_check();
	if (back)
		resume();
	return soc_dram_start(bond);
}

void soc_before_load(void)
{
}

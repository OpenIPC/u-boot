/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

uint32_t soc_init(void)
{
	unsigned int bond;
	uint32_t size;

	rmw16(REG(PM_RTC, 0x0F), 0, 1);
	if (CFG_DISABLED_HALT)
		soc_disabled_check();
	bond = package();
	times_init();
	stamp(ticks() / 12, "IPL+");
	soc_pads_init();
	soc_clocks_init();
	uart_init();
	print("\r\nopenipl " SOC_NAME ", package ");
	print_hex(bond, 2);
	print("\r\n");
	if (CFG_RESET_CAUSE)
		soc_reset_cause();
	soc_bus_init();
	stamp(0, "MIU+");
	if (ddr_init(bond))
		halt("unknown package");
	ddr_trim();
	stamp(0, "MIU-");
	miupll_init(bond);
	soc_clocks_switch();
	soc_rtc_trim();
	soc_analog_trim();
	ddr_open(bond);
	resume_check();
	size = ddr_size();
	if (!size)
		halt("no DRAM");
	print_hex(size >> 20, 3);
	print("h MiB\r\n");
	if (!CFG_FAST_INIT) {
		if (ddr_bist(size))
			halt("BIST failed");
		print("BIST OK\r\n");
	}
	soc_disabled_off();
	soc_publish_package(bond);
	return size;
}

void soc_before_load(void)
{
}

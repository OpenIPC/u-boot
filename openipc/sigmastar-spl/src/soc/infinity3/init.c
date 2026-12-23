/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

uint32_t soc_init(void)
{
	const char *ddr;
	uint32_t size;
	int type, keep = 0;

	times_init();
	type = ddr_type();
	soc_pads_init();
	soc_clocks_init();
	if (CFG_DDR_SET == 3)
		keep = resume_wanted();
	uart_init();
	print("\r\nopenipl " SOC_NAME ", DDR type ");
	print_hex(type, 2);
	print("\r\n");
	if (CFG_DDR_SET != 3)
		keep = resume_wanted();
	if (CFG_RESET_CAUSE && !keep)
		soc_reset_cause();
	stamp(0, "MIU+");
	ddr = ddr_init(type, keep);
	if (!ddr)
		halt("unknown DDR type");
	stamp(0, "MIU-");
	soc_arbiter_init();
	soc_bus_init();
	soc_utmi_init();
	soc_cpu_clock_init();
	soc_clocks_switch();
	if (keep)
		resume_leave();
	ddr_open();
	soc_analog_trim();
	print(ddr);
	print(", ");
	size = ddr_size();
	if (!size)
		halt("no DRAM");
	print_hex(size >> 20, 3);
	print("h MiB\r\n");
	if (ddr_bist(size))
		halt("BIST failed");
	print("BIST OK\r\n");
	return size;
}

void soc_before_load(void)
{
	if (!CFG_SD)
		soc_sd_idle();
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define BIST_FAIL_MARK	0x79

static void bist(uint32_t size)
{
	if (ddr_bist(size)) {
		dram_restart();
		if (ddr_bist(size)) {
			w8(REG(PM_SLEEP, 0x2E), BIST_FAIL_MARK);
			halt("BIST failed");
		}
	}
	print("BIST OK\r\n");
}

uint32_t soc_init(void)
{
	unsigned int bond = r16(REG(CHIPTOP, 0x48)) & 0x3F;
	int resume = CFG_RESUME && resume_wanted();
	uint32_t size = 0;
	const char *name;

	post(0xB001);
	times_init();
	stamp(0, "IPL+");
	soc_clocks_init();
	if (CFG_DISABLED_HALT)
		soc_region_check();
	if (resume)
		resume_ack();
	rmw16(REG(PM_RTC, 0x0F), 0, 1);
	rmw8(REG(PM_SLEEP, 0x30), 0, 0x10);
	if (resume && r16(REG(PMPOR, 0x02)))
		w16(REG(WDT, 0x05), r16(REG(PMPOR, 0x02)));
	uart_init();
	print("\r\nopenipl " SOC_NAME ", package ");
	print_hex(bond, 2);
	print("\r\n");
	if (CFG_RESET_CAUSE)
		soc_reset_cause();
	soc_flash_clocks();
	stamp(0, "MIU+");
	ddr_early();
	name = ddr_init(bond, resume);
	if (!name)
		halt("unknown package");
	print(name);
	print("\r\n");
	ddr_misc();
	ddr_trim();
	miupll_init();
	if (resume) {
		resume_dram();
	} else {
		size = ddr_size();
		if (!size)
			halt("no DRAM");
		print_hex(size >> 20, 3);
		print("h MiB\r\n");
		bist(size);
	}
	stamp(0, "MIU-");
	soc_rtc_pll();
	soc_analog_trim();
	if (resume)
		resume_jump();
	if (CFG_TZ_OPEN)
		tz_open(size);
	if (CFG_DISABLED_HALT)
		soc_disabled_check();
	return size;
}

void soc_before_load(void)
{
}

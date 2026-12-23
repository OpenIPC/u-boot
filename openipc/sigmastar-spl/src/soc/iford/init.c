/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define BIST_FAIL_MARK	0x79
#define RESUME_SIZE	0x8000000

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
	unsigned int bond = r16(REG(CHIPTOP, 0x48)) & 0x7F;
	int resume = CFG_RESUME && resume_wanted();
	const char *name;
	uint32_t size;

	post(0xB001);
	times_init();
	stamp(0, "IPL+");
	uart_init();
	print("\r\nopenipl " SOC_NAME ", package ");
	print_hex(bond, 2);
	print("\r\n");
	soc_clocks_init();
	if (CFG_DISABLED_HALT) {
		soc_region_check();
		soc_disabled_check();
	}
	soc_flash_clocks();
	if (CFG_RESET_CAUSE)
		soc_reset_cause();
	stamp(0, "MIU+");
	name = ddr_init(bond, resume);
	if (!name)
		halt("unknown package");
	print(name);
	print("\r\n");
	ddr_misc();
	ddr_trim();
	miupll_init();
	size = resume ? RESUME_SIZE : ddr_size();
	if (!size)
		halt("no DRAM");
	print_hex(size >> 20, 3);
	print("h MiB\r\n");
	if (ddr_train(size))
		print("DRAM training failed\r\n");
	if (resume)
		resume_dram();
	else if (CFG_BIST)
		bist(size);
	stamp(0, "MIU-");
	soc_analog_trim();
	if (resume)
		resume_jump();
	return size;
}

void soc_before_load(void)
{
}

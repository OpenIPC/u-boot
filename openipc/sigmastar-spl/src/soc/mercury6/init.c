/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define RESUME_MARK	0xBABE

uint32_t soc_init(void)
{
	const struct ddr_board *board;
	unsigned int bond, grade;
	uint32_t size;
	int resume;

	post(0xB001);
	times_init();
	stamp(ticks() / 12, "I");
	soc_clocks_init();
	if (CFG_DISABLED_HALT)
		soc_disabled_check();
	rmw16(REG(PM_RTC, 0x0F), 0, 1);
	bond = r16(REG(CHIPTOP, 0x48)) & 0xF7;
	stamp(ticks() / 12, "IPL+");
	grade = r16(REG(EFUSE, 0x71)) >> 12 & 3;
	soc_pads_init(bond);
	soc_cpu_clock_init();
	uart_init();
	print("\r\nopenipl " SOC_NAME ", package ");
	print_hex(bond, 2);
	print("\r\n");
	if (CFG_DISABLED_HALT && CFG_DDR_SET == 0 && (grade == 1 || grade == 2))
		halt("part not for this loader");
	if (CFG_RESET_CAUSE)
		soc_reset_cause();
	resume = CFG_RESUME && r16(REG(PM_RTC, 0x41)) == RESUME_MARK;
	soc_synths_init();
	stamp(0, "MIU+");
	board = ddr_init(bond, resume);
	if (!board)
		halt("unknown package");
	stamp(0, "MIU-");
	miupll_init(board);
	soc_bus_init();
	soc_clocks_switch();
	soc_analog_trim();
	ddr_open();
	size = ddr_size(bond);
	if (!size) {
		print("DRAM does not answer, again\r\n");
		ddr_restart();
		size = ddr_size(bond);
	}
	if (!size)
		halt("no DRAM");
	print_hex(size >> 20, 3);
	print("h MiB\r\n");
	if (ddr_bist(size))
		halt("BIST failed");
	print("BIST OK\r\n");
	if (CFG_DDR_TRAINING && bond == BOND_EXTERNAL) {
		report("read training", ddr_train_read());
		report("write training", ddr_train_write());
	}
	ddr_finish();
	return size;
}

void soc_before_load(void)
{
	if (r8(REG(PM_TOP, 0x01) + 1) == 1)
		gic_init();
	if (CFG_DDR_SET == 0)
		soc_flash_pads();
	soc_disabled_gate();
	w16(REG(CHIPTOP, 0x1F), 0);
	w16(REG(CHIPTOP, 0x6C), 2);
	w16(REG(CHIPTOP, 0x1F), 1);
	w16(REG(0x1131, 0x10), 0x10);
	w16(REG(CHIPTOP, 0x6C), 3);
}

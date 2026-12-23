/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

uint32_t soc_init(void)
{
	unsigned int bond;
	uint32_t size;

	post(0xB001);
	times_init();
	stamp(ticks() / 12, "I");
	soc_clocks_init();
	if (CFG_DISABLED_HALT)
		soc_disabled_check();
	rmw16(REG(PM_RTC, 0x0F), 0, 1);
	if (CFG_CPU_JTAG)
		rmw16(REG(0x103C, 0x60), 0x0180, 0x0100);
	if (CFG_HW_REV)
		rmw16(REG(0x1001, 0x17), 0, 1);
	if (CFG_CORE_IDAC)
		soc_core_idac();
	bond = r16(REG(CHIPTOP, 0x48)) & 0xFF;
	stamp(ticks() / 12, "IPL+");
	soc_cpu_clock_init();
	uart_init();
	print("\r\nopenipl " SOC_NAME ", package ");
	print_hex(bond, 2);
	print("\r\n");
	if (CFG_RESET_CAUSE)
		soc_reset_cause();
	if (r8(REG(0x1420, 0x00)) & 0x18) {
		w8(REG(0x1420, 0x00), 0xC0);
		w8(REG(0x1420, 0x07), 0x11);
	}
	if (CFG_FAST_INIT) {
		delay_ticks(TICKS_1MS / 2);
		w8(REG(0x1034, 0x00) + 1, 8);
		w8(REG(0x1034, 0x03) + 1, 7);
		w8(REG(0x1034, 0x01), 0x30);
		w8(REG(0x1034, 0x03), 0x9F);
	}
	if (CFG_HW_REV)
		w8x2(REG(0x1503, 0x59), 0x0180);
	stamp(0, "MIU+");
	if (!ddr_init(bond))
		halt("unknown package");
	stamp(0, "MIU-");
	miupll_init();
	soc_bus_init();
	soc_clocks_switch();
	soc_analog_trim();
	size = ddr_size();
	if (!size)
		halt("no DRAM");
	print_hex(size >> 20, 3);
	print("h MiB\r\n");
	if (!CFG_FAST_INIT) {
		if (ddr_bist(size)) {
#if CFG_HW_REV
			print("BIST failed, starting the DRAM again\r\n");
			ddr_restart();
			if (ddr_bist(size)) {
				w8(REG(0x000E, 0x2E), 0x79);
				halt("BIST failed");
			}
#else
			halt("BIST failed");
#endif
		}
		print("BIST OK\r\n");
	}
	if (CFG_DDR_TRAINING) {
		report("read training", ddr_train_read());
		report("write training", ddr_train_write());
	}
	ddr_finish();
	return size;
}

void soc_before_load(void)
{
	gic_init();
#if !CFG_NAND
	nor_init();
#endif
	soc_publish_package(r16(REG(CHIPTOP, 0x48)) & 0xFF);
}

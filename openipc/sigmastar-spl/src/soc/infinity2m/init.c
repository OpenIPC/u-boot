/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

static const struct board boards[] = {
	{ 0x1B, LINE_XM, DDR3_256M, 0x011E },
	{ 0x1D, LINE_SDK, DDR2_64M, 0x021C },
	{ 0x1E, LINE_SDK, DDR3_128M, 0x011E },
	{ 0x1F, LINE_NVR, DDR3_128M, 0x011E },
};

const struct board *board_find(unsigned int bond)
{
	static struct board b;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(boards); i++)
		if (boards[i].bond == bond)
			break;
	if (i == ARRAY_SIZE(boards))
		return 0;
	b = boards[i];
	if (CFG_DDR_SET && bond != 0x1B) {
		b.line = CFG_DDR_SET;
		if (CFG_DDR_SET == LINE_XM && bond == 0x1E)
			b.pll = 0x021C;
	}
	return &b;
}

static void smp_on(void)
{
	uint32_t v;

	asm volatile("mrc p15, 0, %0, c1, c0, 1" : "=r" (v));
	asm volatile("mcr p15, 0, %0, c1, c0, 1; isb" : : "r" (v | 0x40));
}

uint32_t soc_init(void)
{
	unsigned int bond = r8(REG(CHIPTOP, 0x48));
	const struct board *b = board_find(bond);
	uint32_t size;

	smp_on();
	times_init();
	stamp(ticks() / 12, "IPL+");
	if (b)
		soc_pads_init(b);
	soc_clocks_init();
	uart_init();
	print("\r\nopenipl " SOC_NAME ", package ");
	print_hex(bond, 2);
	print("\r\n");
	if (!b)
		halt("unknown package");
	if (CFG_RESET_CAUSE)
		soc_reset_cause(b);
	stamp(0, "MIU+");
	ddr_init(b);
	ddr_trim();
	stamp(0, "MIU-");
	ddr_bandwidth();
	soc_usb_init();
	soc_cpu_clock_init();
	soc_clocks_switch(b);
	soc_analog_trim();
	if (CFG_DISABLED_HALT)
		soc_disabled_check(b);
	soc_disabled_off(b);
	ddr_open();
	if (b->line == LINE_XM) {
		w8x2(REG(0x1034, 0x03), 0x0652);
		w8x2(REG(0x1503, 0x59), 0x0180);
	}
	size = ddr_size();
	if (!size)
		halt("no DRAM");
	print_hex(size >> 20, 3);
	print("h MiB\r\n");
	ddr_bist_reset();
	if (CFG_BIST) {
		if (ddr_bist(size))
			halt("BIST failed");
		print("BIST OK\r\n");
	}
	if (b->line == LINE_XM)
		rmw16(REG(MIU_ANA2, 0x36), 0, 1);
	return size;
}

void soc_before_load(void)
{
	unsigned int bond = r8(REG(CHIPTOP, 0x48));

	if (board_find(bond)->line == LINE_XM)
		soc_publish_package(bond);
}

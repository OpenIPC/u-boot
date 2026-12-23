/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ddr.h"
#include "soc_priv.h"

uint32_t soc_init(void)
{
	uint32_t blocks;
	unsigned int code;

	post(0xB001);
	times_init();
	stamp(ticks() / 12, "I");
	soc_clocks_init();
	blocks = soc_disabled();
	rmw16(REG(PM_RTC, 0x0F), 0, 1);
	stamp(ticks() / 12, "IPL+");
	rmw16(REG(0x103C, 0x60), 0x0380, 0x0080);
	soc_publish_part();
	uart_init();
	print("\r\nopenipl " SOC_NAME ", package ");
	print_hex(r16(REG(CHIPTOP, 0x48)) & 0xF7, 2);
	print("\r\n");
	if (CFG_RESET_CAUSE)
		reset_cause();
	soc_usb_plls();
	stamp(0, "MIU+");
	print(ddr_set.name);
	print("\r\n");
	soc_ddr_init();
	soc_ddr_drive();
	stamp(0, "MIU-");
	soc_clocks_switch();
	soc_trims();

	rmw16(REG(0x1659, 0x03), 0xF000, 0);
	code = dram_code();
	if (!code)
		halt("no DRAM");
	rmw16(REG(0x1659, 0x03), 0xF000, (code & 0xF) << 12);
	print_hex(1u << code, 5);
	print("h MiB\r\n");
	if (dram_bist(BIST_END(1u << code)))
		halt("BIST failed");
	print("BIST OK\r\n");
	rmw16(REG(0x1012, 0x7F), 0, 0x0800);
	if (CFG_DISABLED_OFF)
		soc_disabled_off(blocks);
	return code > 11 ? DRAM_WINDOW : 1u << (20 + code);
}

void soc_before_load(void)
{
}

void soc_loaded(void)
{
}

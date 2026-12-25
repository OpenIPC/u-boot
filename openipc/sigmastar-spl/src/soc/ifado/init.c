/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define BIST_FAIL_MARK	0x79

static void smp_on(void)
{
	uint32_t v;

	asm volatile("mrc p15, 0, %0, c1, c0, 1" : "=r" (v));
	asm volatile("mcr p15, 0, %0, c1, c0, 1; isb" : : "r" (v | 0x40));
}

static int bist_failed(uint32_t size)
{
	print("BIST ");
	if (!ddr_bist(size)) {
		print("OK\r\n");
		return 0;
	}
	print("failed, status ");
	print_hex(r16(REG(MIU_DIG, 0x70)), 4);
	print("\r\n");
	return 1;
}

static void bist(uint32_t size)
{
	if (bist_failed(size)) {
		dram_restart();
		if (bist_failed(size)) {
			w8(REG(PM_SLEEP, 0x2E), BIST_FAIL_MARK);
			halt("BIST failed");
		}
	}
}

uint32_t soc_init(void)
{
	unsigned int bond = r16(REG(CHIPTOP, 0x48)) & 0x7F;
	uint32_t size;

	smp_on();
	post(0xB001);
	times_init();
	stamp(0, "IPL+");
	soc_publish_part();
	soc_clocks_init();
	if (CFG_DISABLED_HALT)
		soc_region_check();
	soc_flash_clocks();
	rmw16(REG(PM_RTC, 0x0F), 0, 1);
	rmw8(REG(PM_SLEEP, 0x30), 0, 0x10);
	uart_init();
	banner("package", bond);
	if (CFG_RESET_CAUSE)
		soc_reset_cause();
	if (soc_auth_fused())
		print("Fuses: secure boot is on\r\n");
#if CFG_GPIO_TABLE
	soc_gpio_table();
#endif
	stamp(0, "MIU+");
	ddr_trim();
	if (!ddr_init(bond))
		halt("unknown package");
	print("DDR:   set up, ");
	ddr_misc();
	if (!is_ddr3())
		ddr_trim();
	miupll_init();
	print("PLL on, ");
	size = ddr_size(bond);
	dram_mib(size >> 20);
	bist(size);
	ddr_arbiter();
	stamp(0, "MIU-");
	if (CFG_WATCHDOG)
		soc_watchdog();
	if (CFG_AUDIO_INIT)
		soc_audio_init();
	soc_analog_trim();
	if (CFG_DISABLED_HALT)
		soc_disabled_check();
	rmw16(REG(0x1511, 0x00), 1, 0);
	return size;
}

void soc_before_load(void)
{
}

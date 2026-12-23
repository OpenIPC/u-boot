/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ddr.h"
#include "soc_priv.h"

#define SLEEP_MARK	REG(PM_RTC, 0x41)
#define BIST_MAX	0x4000000

uint32_t soc_init(void)
{
	uint32_t mib;
	int resume;

	post(0xB001);
	times_init();
	stamp(ticks() / 12, "I");
	soc_clocks_init();
	if (CFG_DISABLED_HALT && r16(REG(CORNER, 0x19)) & 3 &&
	    (r16(REG(CORNER, 0x1A)) | r16(REG(CORNER, 0x1B)) |
	     r16(REG(CORNER, 0x1C)) | r16(REG(CORNER, 0x1D))))
		halt("part with disabled blocks");
	rmw16(REG(PM_RTC, 0x0F), 0, 1);
	stamp(ticks() / 12, "IPL+");
	rmw16(REG(0x103C, 0x60), 0x0380, 0x0080);
	soc_cpu_clock_init();
	uart_init();
	print("\r\nopenipl " SOC_NAME ", package ");
	print_hex(r16(REG(CHIPTOP, 0x48)) & 0xF7, 2);
	print("\r\n");
	if (CFG_RESET_CAUSE)
		reset_cause();
	resume = r16(SLEEP_MARK) == 0xBABE;
	if (resume) {
		print("resume\r\n");
		w16(REG(PM_RTC, 0x00), 0x0200);
		w16(REG(PM_RTC, 0x04), 0);
		rtc_latch();
		w16(REG(PM_RTC, 0x00), 0);
	}
	soc_plls_init();
	stamp(0, "MIU+");
	print(ddr_set.name);
	print("\r\n");
	soc_ddr_init(resume);
	soc_ddr_drive();
	stamp(0, "MIU-");
	soc_clocks_switch();
	soc_trims();
	mib = soc_ddr_size();
	if (!mib)
		halt("no DRAM");
	print_hex(mib, 5);
	print("h MiB\r\n");
	if (dram_bist(mib > 1024 ? BIST_MAX : BIST_END(mib)))
		halt("BIST failed");
	print("BIST OK\r\n");
	soc_rc_clock();
	w16(REG(0x0010, 0x00), 0);
	w16(REG(0x0010, 0x02), 0);
	w16(REG(0x0010, 0x01), 0);
	w16(REG(0x0010, 0x03), 0xFFFF);
	w16(REG(0x0010, 0x0C), 9);
	rmw16(REG(0x1012, 0x7F), 0, 0x0800);
	return mib >= 2048 ? DRAM_WINDOW : mib << 20;
}

void soc_before_load(void)
{
	if (CFG_CHAIN_CUST)
		return;
	w16(REG(0x1122, 0x00), 0x9D);
	w16(REG(0x1018, 0x1F), 0x9D);
}

static void bl31_place(uint32_t at)
{
	unsigned int code = r16(REG(0x1659, 0x0D)) & 0xF;
	uint64_t size = (uint64_t)0x100000 << (code ? code : 16);

	size += size > DRAM_WINDOW ? 0x1000000000 : DRAM_BASE;
	*(volatile uint32_t *)(at + 8) = (size - 0x40000);
	*(volatile uint32_t *)(at + 12) = (size - 0x40000) >> 32;
}

void soc_loaded(void)
{
	if (CFG_CHAIN_CUST)
		return;
	if (CFG_BL31 == 2 && bl31_args.at)
		bl31_place(bl31_args.at);
	if (CFG_PM51)
		pm51_load();
}

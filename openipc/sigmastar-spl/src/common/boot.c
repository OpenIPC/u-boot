/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"

void banner(const char *strap, unsigned int value)
{
	print("\r\nOpenIPC SPL " SPL_VERSION "\r\nSoC:   " SOC_NAME ", ");
	print(strap);
	print(" ");
	print_hex(value, 2);
	print("\r\n");
}

void __attribute__((noreturn)) halt(const char *why)
{
	dram_show("");
	print(why);
	print(" [HALT]\r\n");
	for (;;)
		;
}

static uint32_t memtest(uint32_t size)
{
	uint32_t a, bad = 0;

	for (a = 4; a < size; a <<= 1)
		*(volatile uint32_t *)(DRAM_BASE + a) = ~a;
	for (a = 0x100000; a < 0x120000; a += 4)
		*(volatile uint32_t *)(DRAM_BASE + a) = a * 0x9E3779B1u;
	for (a = 0x100000; a < 0x120000; a += 4)
		bad |= *(volatile uint32_t *)(DRAM_BASE + a) ^ a * 0x9E3779B1u;
	for (a = 4; a < size; a <<= 1)
		if (a != 0x100000)
			bad |= *(volatile uint32_t *)(DRAM_BASE + a) ^ ~a;
	return bad;
}

__attribute__((noinline)) void ddr_done(void)
{
	asm volatile("");
}

void report(const char *what, uint32_t failed)
{
	print(what);
	if (failed) {
		print(" failed, bits ");
		print_hex(failed, 8);
		print("\r\n");
	} else {
		print(" OK\r\n");
	}
}

void __attribute__((noreturn)) boot(void)
{
	uint32_t size, bad, entry;
	const char *why;

	size = soc_init();
	ddr_done();
	bad = memtest(size);
	dram_show(bad ? "" : ", test OK");
	if (bad) {
		report("memtest", bad);
		halt("DRAM");
	}
	soc_before_load();
	stamp(0, "LDR+");
	why = soc_load(size, &entry);
	if (why)
		halt(why);
	print(CFG_CHAIN_CUST ? "Jumping to IPL_CUST\r\n" : "Jumping to U-Boot\r\n");
	uart_drain();
	stamp(0, "JMP+");
	jump_arm(entry);
}

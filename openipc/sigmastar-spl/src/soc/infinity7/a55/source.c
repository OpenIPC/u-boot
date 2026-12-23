/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "a55.h"
#include "../../../../xz/xz_config.h"

#define BOOT_SOURCE	REG(0x0038, 0x70)
#define SOURCE_MASK	0x54BE
#define SOURCE_EMMC4	0x0408
#define SOURCE_EMMC8	0x0088
#define SOURCE_USB	0x1000
#define SOURCE_UART	0x4000
#define UART_PROBE	REG(0x101F, 0x40)
#define UART_PROBE_ON	0x0020

int soc_auth_fused(void)
{
	return r16(BOOT_SOURCE) & 1;
}

static const char *serial_load(uint32_t dram_size, uint32_t *entry)
{
	const char *why;

	post(0x1C00);
	why = store_load(&uart_store, dram_size, entry);
	post(why ? 0x1C01 : 0x1C03);
	return why;
}

const char *soc_load(uint32_t dram_size, uint32_t *entry)
{
	uint16_t source = r16(BOOT_SOURCE) & SOURCE_MASK;
	const char *why;

	xz_crc32_init();
	if (source == SOURCE_EMMC4 || source == SOURCE_EMMC8) {
		soc_emmc_setup(source == SOURCE_EMMC8);
		bootpart_dram = dram_size;
		why = store_load(&bootpart_store, dram_size, entry);
		if (why && CFG_UART_LOAD && r16(UART_PROBE) & UART_PROBE_ON) {
			print(why);
			print("\r\n");
			if (uart_probe())
				why = serial_load(dram_size, entry);
		}
	} else if (CFG_UART_LOAD && source == SOURCE_UART) {
		why = serial_load(dram_size, entry);
	} else {
		print("boot source ");
		print_hex(source, 4);
		print("\r\n");
		why = source == SOURCE_USB ? "USB loading is not supported" :
					     "unknown boot source";
	}
	if (!why && !CFG_CHAIN_CUST)
		why = bl31_enter_with(entry);
	if (!why)
		soc_loaded();
	return why;
}

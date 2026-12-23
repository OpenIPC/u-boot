/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "soc_priv.h"
#include "../../../xz/xz_config.h"

#define BOOT_SOURCE	REG(0x0038, 0x70)
#define SOURCE_NAND	0x04
#define SOURCE_NOR	0x20

extern const struct store nand_store __attribute__((weak));

int soc_auth_fused(void)
{
	return r16(BOOT_SOURCE) & 1;
}

void soc_uart_progress(int at, uint32_t n)
{
	w16(REG(MAILBOX, at ? 0x02 : 0x01), n);
}

void soc_nand_setup(void)
{
	w16(REG(MAILBOX, 0x02), 0x20);
	w16(REG(CHIPTOP, 0x50), 0);
	w16(REG(SOC_QSPI, 0x7A), 0);
	w16(REG(PM_CLKGEN, 0x35), 8);
}

void soc_nand_clock(uint8_t mhz)
{
	int sdk = board_find(r8(REG(CHIPTOP, 0x48)))->line == LINE_SDK;

	if (sdk)
		rmw8(REG(CLKGEN, 0x6D), 0x20, 0);
	w8(REG(PM_CLKGEN, 0x20) + 1, sdk && mhz >= 86 ? 0x18 : 0x10);
	rmw8(REG(PM_CLKGEN, 0x20) + 1, 0, 0x40);
	w16(REG(0x000F, 0x01), 0x1011);
}

const char *soc_load(uint32_t dram_size, uint32_t *entry)
{
	uint16_t source = r16(BOOT_SOURCE) & (SOURCE_NAND | SOURCE_NOR);

	if (CFG_SD && !store_load(&sd_store, dram_size, entry))
		return 0;
	if (source == SOURCE_NOR)
		return store_load(&nor_store, dram_size, entry);
	if (source == SOURCE_NAND) {
		if (!&nand_store)
			return "SPI NAND is not built in";
		return store_load(&nand_store, dram_size, entry);
	}
	if (CFG_UART_LOAD) {
		xz_crc32_init();
		return store_load(&uart_store, dram_size, entry);
	}
	return "no boot source";
}

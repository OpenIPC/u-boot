/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "soc_priv.h"

#define BOOT_SOURCE	REG(0x0038, 0x70)
#define SOURCE_NOR	0x0002
#define SOURCE_NAND	0x0004
#define SOURCE_EMMC	0x0008
#define SOURCE_NAND_SD	0x0010
#define SOURCE_NOR_SD	0x0020
#define SOURCE_USB	0x1000
#define SOURCE_MASK	0x10BE
#define NO_CARD		REG(0x101F, 0x21)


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
	(void)mhz;
}

const char *soc_load(uint32_t dram_size, uint32_t *entry)
{
	uint16_t source = r16(BOOT_SOURCE) & SOURCE_MASK;

	if (CFG_SD && source & (SOURCE_NAND_SD | SOURCE_NOR_SD) && !(r16(NO_CARD) & 1) &&
	    !store_load(&sd_store, dram_size, entry))
		return 0;
	if (source & (SOURCE_NOR | SOURCE_NOR_SD))
		return store_load(&nor_store, dram_size, entry);
	if (CFG_NAND && source & (SOURCE_NAND | SOURCE_NAND_SD))
		return store_load(&nand_store, dram_size, entry);
	if (CFG_EMMC && source & SOURCE_EMMC)
		return store_load(&emmc_store, dram_size, entry);
	print("boot source ");
	print_hex(source, 4);
	print("\r\n");
	if (source == SOURCE_USB)
		return "nothing loads from USB";
	if (CFG_UART_LOAD)
		return store_load(&uart_store, dram_size, entry);
	return "this boot source is not built in";
}

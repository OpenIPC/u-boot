/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "soc_priv.h"
#include "../../../xz/xz_config.h"

#define NOR_WINDOW	0x14000000u
#define NOR_WINDOW_SIZE	0x800000
#define SMALL		0x100

#define PAGE_TABLE	0x20004000u
#define SECT_NORMAL	0x00001C0Eu
#define SECT_DEVICE	0x00000C16u

#define BOOT_SOURCE	REG(DID, 0x70)
#define SOURCE_SPI_NAND	0x04
#define SOURCE_EMMC	0x08
#define SOURCE_NAND	0x10
#define SOURCE_NOR	0x20

int nor_setup(void)
{
	w16(REG(SOC_QSPI, 0x66), 0x000F);
	w16(REG(SOC_QSPI, 0x67), 0x8000);
	w8(REG(SOC_QSPI, 0x72), 2);
	return 0;
}

static void map(void)
{
	volatile uint32_t *t = (volatile uint32_t *)PAGE_TABLE;
	uint32_t mib;

	for (mib = 0; mib < 0x1000; mib++) {
		uint32_t a = mib << 20;
		int cached = a - DRAM_BASE < 0x8000000 || mib == 0xA00 ||
			     a - NOR_WINDOW < NOR_WINDOW_SIZE;

		t[mib] = a | (cached ? SECT_NORMAL : SECT_DEVICE);
	}
}

int nor_read(uint32_t from, uint32_t to, uint32_t len)
{
	if (from > NOR_WINDOW_SIZE || len > NOR_WINDOW_SIZE - from)
		return -1;
	if (len < SMALL) {
		while (len--)
			w8(to++, r8(NOR_WINDOW + from++));
		return 0;
	}
	map();
	mmu_on(PAGE_TABLE);
	memcpy((void *)to, (const void *)(NOR_WINDOW + from), len);
	mmu_off();
	return 0;
}

int soc_auth_fused(void)
{
	return r16(BOOT_SOURCE) & 1;
}

void soc_uart_progress(int at, uint32_t n)
{
	(void)at;
	(void)n;
}

static const char *load(uint32_t dram_size, uint32_t *entry)
{
	uint16_t source = r16(BOOT_SOURCE) & 0x3C;

	if (CFG_SD) {
		if (!store_load(&sd_store, dram_size, entry))
			return 0;
		soc_sd_idle();
	}
	switch (source) {
	case SOURCE_NOR:
		return store_load(&nor_store, dram_size, entry);
	case SOURCE_SPI_NAND:
		return "SPI NAND is not supported yet";
	case SOURCE_NAND:
		return "parallel NAND is not supported yet";
	case SOURCE_EMMC:
		return "eMMC is not supported";
	}
	return "unknown boot source";
}

const char *soc_load(uint32_t dram_size, uint32_t *entry)
{
	const char *why = load(dram_size, entry);

	if (!CFG_UART_LOAD || !why)
		return why;
	print(why);
	print("\r\n");
	while (!uart_probe())
		;
	return store_load(&uart_store, dram_size, entry);
}

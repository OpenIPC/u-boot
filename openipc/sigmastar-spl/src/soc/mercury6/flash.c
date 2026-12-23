/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "soc_priv.h"

#define BOOT_SOURCE	REG(0x0038, 0x70)
#define SOURCE_USB	0x1000
/* alone: on the other controller, which has no driver here */
#define SOURCE_EMMC	0x0008
#define SOURCE_MASK	0x14BE

#define PAD_DRIVE	REG(PM_PADS, 0x14)

extern const struct store nand_store __attribute__((weak));

int soc_auth_fused(void)
{
	return r16(BOOT_SOURCE) & 1;
}

void soc_uart_progress(int at, uint32_t n)
{
	w16(REG(MAILBOX, at ? 0x02 : 0x01), n);
}

void soc_flash_pads(void)
{
	w16(REG(CHIPTOP, 0x50), 0);
	w16(REG(SOC_QSPI, 0x7A), 0);
	w16(REG(PM_CLKGEN, 0x35), 8);
}

void soc_nand_setup(void)
{
	soc_flash_pads();
}

void soc_nand_clock(uint8_t mhz)
{
	uint8_t sel = 0x14;

	if (mhz >= 108) {
		sel = 0x0C;
	} else if (mhz >= 104) {
		w16(REG(0x1030, 0x01), 0);
		w16(REG(0x1039, 0x00), 0x7627);
		w16(REG(0x1039, 0x01), 0x42);
		w16(REG(0x1039, 0x27), 1);
		w16(REG(0x1039, 0x36), 0);
		sel = 0x04;
	} else if (mhz >= 86) {
		rmw8(REG(CLKGEN, 0x6D), 0x20, 0);
		sel = 0x08;
	}
	if (sel == 0x0C)
		rmw16(PAD_DRIVE, 0, 0x80);
	w8(REG(PM_CLKGEN, 0x20) + 1, sel);
	rmw8(REG(PM_CLKGEN, 0x20) + 1, 0, 0x20);
	if (sel != 0x0C && sel != 0x14)
		rmw16(PAD_DRIVE, 0, 0x80);
}

const char *soc_load(uint32_t dram_size, uint32_t *entry)
{
	uint16_t source = r16(BOOT_SOURCE) & SOURCE_MASK;

	if (CFG_SD && !store_load(&sd_store, dram_size, entry))
		return 0;
	if (CFG_EMMC && source & SOURCE_EMMC && source != SOURCE_EMMC)
		return store_load(&emmc_store, dram_size, entry);
	switch (source) {
	case 0x0002:
	case 0x0020:
		return store_load(&nor_store, dram_size, entry);
	case 0x0004:
	case 0x0010:
		if (!&nand_store)
			return "SPI NAND is not built in";
		return store_load(&nand_store, dram_size, entry);
	}
	print("boot source ");
	print_hex(source, 4);
	print("\r\n");
	if (CFG_UART_LOAD)
		return store_load(&uart_store, dram_size, entry);
	return source == SOURCE_USB ? "USB loading is not supported" : "no boot source";
}

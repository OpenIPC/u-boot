/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "soc_priv.h"

#define BOOT_SOURCE	REG(PM_CLKGEN, 0x1F)
#define SOURCE_FLASH	0x10
#define SOURCE_NOR	0x18
#define SOURCE_MASK	0x18
#define SOURCE_NAND_SD	0x11
#define SOURCE_NOR_SD	0x18
#define SOURCE_ALL	0x19

/* the size's third byte tells a signed image */
#define IMAGE_MARK	0xA000000Au
#define SIGNED		0xFA

extern const struct store nand_store __attribute__((weak));

void soc_flash_clock(void)
{
	w8(REG(CLKGEN, 0x32), 0x04);
	rmw8(REG(CLKGEN, 0x32), 0, 0x10);
	w8(REG(PM_CLKGEN, 0x20) + 1, 0x10);
	rmw8(REG(PM_CLKGEN, 0x20) + 1, 0, 0x40);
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
	int fast = mhz >= 0x6C;

	if (!SOC_NAND_FAST || mhz < 0x56) {
		soc_flash_clock();
		return;
	}
	if (!fast)
		rmw8(REG(CLKGEN, 0x6D), 0x20, 0);
	w8(REG(CLKGEN, 0x32), fast ? 0x00 : 0x04);
	rmw8(REG(CLKGEN, 0x32), 0, 0x10);
	w8(REG(PM_CLKGEN, 0x20) + 1, fast ? 0x1C : 0x18);
	rmw8(REG(PM_CLKGEN, 0x20) + 1, 0, 0x40);
	rmw16(REG(PM_USB_CTRL, 0x01), 0, 0x1000);
}

int soc_auth_fused(void)
{
	return *(volatile uint8_t *)IMAGE_MARK == SIGNED || r16(REG(DID, 0x70)) & 1;
}

void soc_uart_progress(int at, uint32_t n)
{
	(void)at;
	(void)n;
}

static const char *load(uint32_t dram_size, uint32_t *entry)
{
	uint16_t source = r16(BOOT_SOURCE) >> 10 & SOURCE_ALL;

	if (CFG_SD && (!SOC_SD_STRAPS || CFG_SD == 2 || source == SOURCE_NAND_SD || source == SOURCE_NOR_SD) &&
	    !store_load(&sd_store, dram_size, entry))
		return 0;
	if (!(source & SOURCE_FLASH))
		return "started over USB";
	if ((source & SOURCE_MASK) == SOURCE_NOR)
		return store_load(&nor_store, dram_size, entry);
	if (!&nand_store)
		return "SPI NAND is not built in";
	return store_load(&nand_store, dram_size, entry);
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

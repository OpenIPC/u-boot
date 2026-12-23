/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "soc_priv.h"

#if CFG_NAND
#define FLASH_STORE	nand_store
#else
#define FLASH_STORE	nor_store
#endif

#define BOOT_SOURCE	REG(0x0038, 0x70)
#define SOURCE_MASK	0x54BE
#define SOURCE_UART	0x4000
#define SOURCE_USB	0x1000
#define SOURCE_SD	0x0030
#define SOURCE_EMMC	0x0408
#define SD_FUSE_OFF	REG(EFUSE, 0x10)
#define SD_FUSE_ON	REG(EFUSE, 0x11)
#define UART_PROBE	REG(0x101F, 0x40)
#define UART_PROBE_ON	0x0020

void soc_nor_setup(void)
{
	if (CFG_POST_CODES)
		*(volatile uint32_t *)REG(MAILBOX, 0x02) = 0x20;
	w16(REG(CHIPTOP, 0x50), 0);
	w16(REG(SOC_QSPI, 0x7A), 0);
	rmw16(REG(0x1007, 0x1A), 1, 1);
	rmw16(REG(0x1007, 0x34), 1, 1);
	w16(REG(PM_CLKGEN, 0x35), 8);
}

void soc_nor_clock(uint8_t mhz)
{
	uint8_t sel;

	w8(REG(CLKGEN, 0x32), 0);
	rmw8(REG(CLKGEN, 0x32), 0, 0x10);
	if (mhz >= 108) {
		sel = 0x0C;
	} else if (mhz >= 104) {
		w16(REG(0x1039, 0x00), 0x7627);
		w16(REG(0x1039, 0x01), 0x42);
		w8(REG(0x1039, 0x33), 0);
		w8(REG(0x1039, 0x34), 2);
		w8(REG(0x1039, 0x37), 0);
		w8(REG(0x1039, 0x36), 0);
		sel = 0x04;
	} else if (mhz >= 86) {
		sel = 0x08;
	} else {
		sel = 0x14;
	}
	w8(REG(PM_CLKGEN, 0x20) + 1, sel);
	rmw8(REG(PM_CLKGEN, 0x20) + 1, 0, 0x20);
	if (sel == 0x08)
		rmw8(REG(CLKGEN, 0x6D), 0x20, 0);
}

#if CFG_NAND
void soc_nand_setup(void)
{
	soc_nor_setup();
	w16(REG(SOC_QSPI, 0x67), 0x4000);
}

int soc_nand_ecc(void)
{
	return 9 >> (r16(REG(CORNER, 0x3E)) & 3) & 1;
}
#endif

int soc_auth_fused(void)
{
	return r16(BOOT_SOURCE) & 1;
}

void soc_uart_progress(int at, uint32_t n)
{
	w16(REG(MAILBOX, at ? 0x02 : 0x01), n);
}

static const char *sd_load(uint32_t dram_size, uint32_t *entry)
{
	const char *why = "SD loading is fused off";

	if (r16(SD_FUSE_ON) & 0x10 || !(r16(SD_FUSE_OFF) & 1))
		why = store_load(&sd_store, dram_size, entry);
	if (!why)
		post(0xA003);
	return why;
}

const char *soc_load(uint32_t dram_size, uint32_t *entry)
{
	uint16_t source = r16(BOOT_SOURCE) & SOURCE_MASK;
	const char *why;

	if (CFG_UART_LOAD && (source == SOURCE_UART ||
			      (r16(UART_PROBE) & UART_PROBE_ON && uart_probe()))) {
		post(0x1C00);
		why = store_load(&uart_store, dram_size, entry);
		post(why ? 0x1C01 : 0x1C03);
		return why;
	}
	if (CFG_USB && source == SOURCE_USB)
		return store_load(&usb_store, dram_size, entry);
	if (CFG_EMMC && source == SOURCE_EMMC)
		return store_load(&emmc_store, dram_size, entry);
	if (CFG_UART_LOAD && !(source & (0x02 | 0x04 | 0x10 | 0x20))) {
		print("boot source ");
		print_hex(source, 4);
		print("\r\n");
		if (source == SOURCE_USB)
			return "USB loading is not supported";
	}
	if (CFG_FAST_BOOT)
		fast_boot(&FLASH_STORE, dram_size);
	if (CFG_SD == 2 || (CFG_SD && source & SOURCE_SD)) {
		why = sd_load(dram_size, entry);
		if (!why)
			return 0;
		print(why);
		print(", trying the flash\r\n");
		return store_load(&FLASH_STORE, dram_size, entry);
	}
	why = store_load(&FLASH_STORE, dram_size, entry);
	if (why && CFG_SD) {
		print(why);
		print(", trying the SD card\r\n");
		why = sd_load(dram_size, entry);
	}
	return why;
}

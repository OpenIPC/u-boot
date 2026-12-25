/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "../../store/nand.h"
#include "regs.h"
#include "soc_priv.h"
#include "../../../xz/xz_config.h"

#define BOOT_SOURCE	REG(DIDKEY, 0x70)
#define SOURCE_NAND	0x000C
#define SOURCE_NOR	0x0030
#define SOURCE_USB	0x1000
#define ROM_SERIAL	0x1C06

extern const struct store sd_store;

void soc_nor_setup(void)
{
}

void soc_nor_clock(uint8_t mhz)
{
	uint16_t sel = mhz >= 108 ? 0x1C00 : mhz >= 86 ? 0x1800 : 0x1000;

	rmw16(REG(PM_SLEEP, 0x20), 0x7F00, sel);
	rmw16(REG(PM_SLEEP, 0x20), 0x7F00, sel | 0x4000);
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

extern uint8_t __monitor_start[], __monitor_end[], __monitor_load[];
extern uint32_t handoff_start[], handoff_entry;

uint32_t handoff_install(uint32_t entry)
{
	memcpy(__monitor_start, __monitor_load, __monitor_end - __monitor_start);
	*(volatile uint32_t *)&handoff_entry = entry;
	miu_flush();
	asm volatile("mcr p15, 0, %0, c7, c5, 0; dsb; isb" : : "r" (0));
	return (uint32_t)handoff_start;
}

#if CFG_CHAIN_CUST

#define SHARED		0x22440000u
#define SHARED_END	0x23300000u
#define SHARED_MAGIC	0x2E4D4853	/* "SHM." */
#define RECORDS		(SHARED + 0x60)
#define RECORDS_SIZE	0x504
#define IMAGE_BUF	(SHARED + 0x580)
#define TABLES		(IMAGE_BUF + 0x800000)
#define TABLE_SIZE	0x800
#define TABLE_FIRST	0x1000
#define TABLE_LAST	0x40000

struct shared {
	uint32_t magic, count, next, end;
	struct {
		uint32_t tag, at;
	} block[3];
};

/* IPL_CUST looks up the flash tables, its log and a buffer here */
static int share(void)
{
	static const struct shared head = {
		SHARED_MAGIC, 3, TABLES + 2 * TABLE_SIZE, SHARED_END,
		{ { 0x5245432E, RECORDS }, { 0x494D472E, IMAGE_BUF }, { 0x43495342, TABLES } },
	};
	uint32_t at, to = TABLES;

	memset((void *)RECORDS, 0, RECORDS_SIZE);
	memcpy((void *)SHARED, &head, sizeof(head));
	for (at = TABLE_FIRST; at < TABLE_LAST; at += TABLE_SIZE) {
		if (nor_read(at, TABLES + TABLE_SIZE, TABLE_SIZE))
			return -1;
		if (!memcmp((void *)(TABLES + TABLE_SIZE), "SSTARSEMICIS0001", 16))
			return 0;
		if (to == TABLES && !memcmp((void *)(TABLES + TABLE_SIZE + 0x100), "NRIF", 4)) {
			memcpy((void *)TABLES, (void *)(TABLES + TABLE_SIZE), TABLE_SIZE);
			to = 0;
		}
	}
	return -1;
}

#endif

static const char *flash_load(uint32_t dram_size, uint32_t *entry)
{
	uint16_t source = r16(BOOT_SOURCE);

	if (source & SOURCE_NAND && !(source & SOURCE_NOR))
		return CFG_NAND ? store_load(&nand_store, dram_size, entry) :
				  "SPI NAND is not built in";
	if (source & SOURCE_USB && !(source & SOURCE_NOR))
		return "booted from USB, which is not supported";
	return store_load(&nor_store, dram_size, entry);
}

const char *soc_load(uint32_t dram_size, uint32_t *entry)
{
	const char *why = "";

	if (CFG_UART_LOAD && r16(REG(MAILBOX, 0x03)) == ROM_SERIAL) {
		why = store_load(&uart_store, dram_size, entry);
	} else {
		if (CFG_SD == 2)
			why = store_load(&sd_store, dram_size, entry);
		if (why)
			why = flash_load(dram_size, entry);
		if (why && CFG_SD == 1) {
			print(why);
			print(", trying the SD card\r\n");
			why = store_load(&sd_store, dram_size, entry);
		}
	}
#if CFG_CHAIN_CUST
	if (!why && *entry == SOC_CUST_ADDR && share())
		why = "no flash tables for IPL_CUST";
#endif
	if (CFG_UART_LOAD && why) {
		print(why);
		print("\r\n");
		uart_wait_tabs();
		why = store_load(&uart_store, dram_size, entry);
	}
	if (!why)
		*entry = handoff_install(*entry);
	return why;
}

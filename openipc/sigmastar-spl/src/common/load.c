/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "../../xz/xz_config.h"

#define BACKUP_TRIES	4

static const char *stage_load(const struct store *from, struct extent *e,
			      uint32_t dram_size, uint32_t *entry)
{
#if CFG_CHAIN_CUST
	uint32_t name;

	if (!CFG_UART_LOAD || from != &uart_store)
		return cust_load(from, e, entry);
	if (from->read(e, 0, HEADER_ADDR, 16))
		return "the serial line does not read";
	name = get_le32((uint8_t *)HEADER_ADDR + 4);
	if (name == CUST_MAGIC || name == CUST_PLAIN)
		return cust_load(from, e, entry);
#endif
	return uboot_load(from, e, dram_size, entry);
}

const char *store_load(const struct store *from, uint32_t dram_size, uint32_t *entry)
{
	struct extent e = {
		.name = CFG_CHAIN_CUST ? "IPL_CUST" : "UBOOT",
		.at = CFG_CHAIN_CUST ? from->cust_at : from->uboot_at,
		.size = UBOOT_MAX,
	};
	unsigned int tries;
	const char *why;

	print("Trying to boot from ");
	print(from->name);
	print("\r\n");
	if (from->init && from->init())
		return "the boot device does not answer";
	if (from->find && from->find(&e, -1) < 0)
		return "no such partition";
	for (tries = 0;; tries++) {
		stamp(0, "LoadBL+");
		why = stage_load(from, &e, dram_size, entry);
		stamp(0, "LoadBL-");
		if (!why || tries == BACKUP_TRIES || !e.backup || e.backup == e.copy ||
		    !from->find || from->find(&e, e.backup))
			return why;
		print(why);
		print(", trying the backup\r\n");
	}
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "soc_priv.h"

#define PM51_ADDR	0x21000000u
#define PM51_HDR	16
#define PM51_MAGIC	0x31354D50

void pm51_load(void)
{
	uint32_t at = bootpart_after_uboot(), len;
	struct bdma b = { .mode = BDMA_PM51, .src = PM51_ADDR - DRAM_BASE + PM51_HDR };

	if (auth_wanted())
		at += AUTH_SIG;
	if (soc_bootpart_read(at, PM51_ADDR, PM51_HDR))
		return;
	len = *(volatile uint16_t *)(PM51_ADDR + 4);
	if (*(volatile uint32_t *)PM51_ADDR != PM51_MAGIC || !len ||
	    soc_bootpart_read(at, PM51_ADDR, PM51_HDR + len)) {
		print("no PM51 firmware\r\n");
		return;
	}
	miu_flush();
	b.len = len;
	bdma_run(&b);
}

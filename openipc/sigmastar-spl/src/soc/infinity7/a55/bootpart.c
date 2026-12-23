/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "a55.h"
#include "../../../../xz/xz_config.h"

#define SELF		0xA0000000u
#define SIGNATURE	0x100
#define UIMAGE_MAGIC	0x27051956
#define UIMAGE_OS	28
#define OS_TF_A		25

uint32_t bootpart_dram;
static uint32_t uboot_at;

/* for a build without src/store/emmc.c, which has its own */
__attribute__((weak, noinline)) int soc_bootpart_init(void)
{
	return -1;
}

__attribute__((weak, noinline)) int soc_bootpart_read(uint32_t from, uint32_t to, uint32_t len)
{
	(void)from;
	(void)to;
	(void)len;
	return -1;
}

static uint32_t image_len(uint32_t at)
{
	return *(volatile uint16_t *)(at + 8) | (uint32_t)*(volatile uint8_t *)(at + 10) << 16;
}

static int look(uint32_t at)
{
	return soc_bootpart_read(at, HEADER_ADDR, UIMAGE_HDR);
}

static int find(struct extent *e, int copy)
{
	const uint8_t *hdr = (const uint8_t *)HEADER_ADDR;
	uint32_t at = *(volatile uint16_t *)(SELF + 8) + SIGNATURE, next;
	const char *why;

	(void)copy;
	if (look(at))
		return -1;
	if (get_le32(hdr + 4) == CUST_MAGIC) {
		if (CFG_CHAIN_CUST) {
			e->at = at;
			return 0;
		}
		at += image_len(HEADER_ADDR) + SIGNATURE;
		if (look(at))
			return -1;
	}
	if (CFG_BL31 && get_be32(hdr) == UIMAGE_MAGIC && hdr[UIMAGE_OS] == OS_TF_A) {
		why = bl31_load(at, bootpart_dram, &next);
		if (why) {
			print(why);
			print("\r\n");
			return -1;
		}
		at = next;
	}
	e->at = uboot_at = at;
	return 0;
}

static int read(const struct extent *e, uint32_t from, uint32_t to, uint32_t len)
{
	return soc_bootpart_read(e->at + from, to, len);
}

uint32_t bootpart_after_uboot(void)
{
	return uboot_at + UIMAGE_HDR + get_be32((const uint8_t *)HEADER_ADDR + 12);
}

const struct store bootpart_store = {
	.name = "eMMC boot partition",
	.init = soc_bootpart_init,
	.find = find,
	.read = read,
};

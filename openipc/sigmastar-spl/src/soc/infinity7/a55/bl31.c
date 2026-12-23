/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "a55.h"
#include "../../../../xz/xz_config.h"

#define BL31_MAX	0x40000
#define BL31_LOW	0x40000
#define UIMAGE_ARCH	29
#define ARCH_ARM64	0x16

struct bl31_args bl31_args;

static int is_arm64(void)
{
	return ((const uint8_t *)HEADER_ADDR)[UIMAGE_ARCH] == ARCH_ARM64;
}

#if CFG_BL31

const char *bl31_load(uint32_t at, uint32_t dram_size, uint32_t *next)
{
	const uint8_t *hdr = (const uint8_t *)HEADER_ADDR;
	uint32_t size = get_be32(hdr + 12), to = get_be32(hdr + 16);
	uint32_t hcrc = get_be32(hdr + 4), dcrc = get_be32(hdr + 24);

	memset((void *)(HEADER_ADDR + 4), 0, 4);
	if (xz_crc32(hdr, UIMAGE_HDR, 0) != hcrc)
		return "bad BL31 header CRC";
	if (!size || size > BL31_MAX || to < DRAM_BASE + BL31_LOW ||
	    to - DRAM_BASE > dram_size - BL31_MAX ||
	    (to < HEADER_ADDR + UIMAGE_HDR && HEADER_ADDR < to + BL31_MAX))
		return "bad BL31 load address";
	memset((void *)to, 0, BL31_MAX);
	if (soc_bootpart_read(at + UIMAGE_HDR, to, size))
		return "BL31 does not read";
	if (xz_crc32((const uint8_t *)to, size, 0) != dcrc)
		return "bad BL31 data CRC";
	bl31_args.at = to;
	*next = at + UIMAGE_HDR + ((size + 0xFF) & ~0xFFu);
	return 0;
}

#else

const char *bl31_load(uint32_t at, uint32_t dram_size, uint32_t *next)
{
	(void)at;
	(void)dram_size;
	(void)next;
	return "no BL31 support";
}

#endif

const char *bl31_enter_with(uint32_t *entry)
{
	if (!bl31_args.at)
		return is_arm64() ? "a 64-bit U-Boot needs BL31" : 0;
	bl31_args.uboot = *entry;
	bl31_args.arm64 = is_arm64();
	*entry = (uint32_t)bl31_enter;
	return 0;
}

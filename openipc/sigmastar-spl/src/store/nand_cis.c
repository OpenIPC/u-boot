/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "nand.h"
#include "../../xz/xz_config.h"

#define SCAN_STEP	0x80	/* the mask ROM's: pages, whatever the block size */
#define SCAN_END	0x280
#define BLOCK_64	0x40
#define LIST_PAGE	2
#define LIST_HALF	0x22
#define PAGE_2K		0x800

#define SNI_LEN		0x200
#define SNI_CRC		0x1DC
#define SNI_MORE	0x50
#define SNI_PROFILE	0x64
#define SNIF_LEN	0x400
#define SNIF_AT		0x100
#define SNIF_CRC	0x2F8
#define SNIF_PROFILE	0x48
#define GENERIC_ID	0xEE

#define IS_SNIF		(SOC_NAND_PARTS == NAND_PARTS_SNIF)
#define RECORD_LEN	(IS_SNIF ? SNIF_LEN : SNI_LEN)

/* what is not 2 KiB pages, 64 of them a block, in one plane */
static const struct {
	uint8_t id[2], page_shift, pages_shift, planes, dies;
} odd_chips[] = {
	{ { 0x2C, 0x24 }, 11, 6, 2, 1 },
	{ { 0xC2, 0x22 }, 11, 6, 2, 1 },
	{ { 0xC2, 0x20 }, 11, 6, 2, 1 },
	{ { 0xE5, 0x72 }, 11, 6, 2, 1 },
	{ { 0xE5, 0xF2 }, 11, 6, 2, 1 },
	{ { 0xE5, 0xF4 }, 11, 6, 2, 1 },
	{ { 0xC2, 0x37 }, 12, 6, 1, 1 },
	{ { 0xB4, 0x68 }, 12, 6, 1, 1 },
	{ { 0xC9, 0xD4 }, 12, 6, 1, 1 },
	{ { 0x98, 0xCD }, 12, 6, 1, 1 },
	{ { 0xEF, 0xAB }, 11, 6, 1, 2 },
	{ { 0xC8, 0x0A }, 11, 6, 1, 2 },
};

static uint8_t log2_of(uint32_t v)
{
	uint8_t n = 0;

	while (v >>= 1)
		n++;
	return n;
}

void nand_geometry(const struct nand_info *info)
{
	unsigned int i;

	nand.info = info;
	nand.page = 2048;
	nand.spare = 64;
	nand.pages = 64;
	nand.blocks = 1024;
	nand.planes = nand.dies = 1;
	for (i = 0; !info && i < ARRAY_SIZE(odd_chips); i++)
		if (!memcmp(odd_chips[i].id, nand.id, 2)) {
			nand.page = 1 << odd_chips[i].page_shift;
			nand.pages = 1 << odd_chips[i].pages_shift;
			nand.planes = odd_chips[i].planes;
			nand.dies = odd_chips[i].dies;
			if (nand.dies > 1)
				nand.blocks = 2048;
		}
	if (info) {
		nand.page = info->page;
		nand.spare = info->spare;
		nand.pages = info->pages;
		nand.blocks = info->blocks;
		nand.planes = info->planes;
		if (nand.more && nand.more->flags & NAND_MULTI_DIES)
			nand.dies = 2;
	}
	nand.page_shift = log2_of(nand.page);
	nand.block_shift = nand.page_shift + log2_of(nand.pages);
}

static int power_of_2(uint32_t v)
{
	return v && !(v & (v - 1));
}

static int is_ours(const struct nand_info *info)
{
	return info->id_len && info->id_len <= sizeof(nand.id) &&
	       !memcmp(info->id, nand.id, info->id_len);
}

/* the record at SOC_NAND_RECORD: 1 this chip's, 0 some other chip's, -1 none */
static int record_kind(void)
{
	static const char sni[] = "MSTARSEMIUSFDCIS", more[] = "SSTARSEMISNIV000";
	const uint8_t *r = (const uint8_t *)SOC_NAND_RECORD;
	const struct nand_info *info;

	if (IS_SNIF) {
		r += SNIF_AT;
		if (memcmp(r, "SNIF", 4) || xz_crc32(r + 8, SNIF_CRC, 0) != get_le32(r + 4))
			return -1;
		info = (const struct nand_info *)(r + 8);
	} else {
		int has_more = !memcmp(r + SNI_MORE, more, 16);

		if (memcmp(r, sni, 16) ||
		    (has_more && xz_crc32(r, SNI_CRC, 0) != get_le32(r + SNI_CRC)))
			return -1;
		info = (const struct nand_info *)(r + 16);
	}
	return is_ours(info);
}

static void record_use(void)
{
	const uint8_t *r = (const uint8_t *)SOC_NAND_RECORD;
	const struct nand_info *info;

	if (IS_SNIF) {
		nand.more = (const struct nand_profile *)(r + SNIF_AT + SNIF_PROFILE);
		info = (const struct nand_info *)(r + SNIF_AT + 8);
	} else {
		if (!memcmp(r + SNI_MORE, "SSTARSEMISNIV000", 16))
			nand.more = (const struct nand_profile *)(r + SNI_PROFILE);
		info = (const struct nand_info *)(r + 16);
	}
	if (nand.soc_ecc && nand.more)
		nand_ecc_use(nand.more->ecc.type);
	if (!CFG_NAND_TABLE)
		nand.more = 0;
	if (power_of_2(info->page) && info->page >= PAGE_2K && info->page <= NAND_PAGE_MAX &&
	    power_of_2(info->pages) && info->blocks)
		nand_geometry(info);
	else
		nand.more = 0;
}

static int record_read(uint32_t page, uint32_t column)
{
	memset((void *)SOC_NAND_RECORD, 0, RECORD_LEN);
	if (nand_page_read(page, column, SOC_NAND_RECORD, RECORD_LEN) >= NAND_TIMEOUT)
		return -1;
	return record_kind();
}

static int list_page(uint32_t page)
{
	const char *magic = IS_SNIF ? "SNIF" : "MSTARSEMIUSFDCIS";
	const uint32_t len = IS_SNIF ? 4 : 16, info = IS_SNIF ? 8 : 16;
	uint32_t head[8], column;

	for (column = 0; column < nand.page; column += RECORD_LEN) {
		if (nand_page_read(page, column + (IS_SNIF ? SNIF_AT : 0), (uint32_t)head,
				   sizeof(head)) >= NAND_TIMEOUT || memcmp(head, magic, len))
			return -1;
		if (is_ours((const struct nand_info *)((uint8_t *)head + info)) &&
		    record_read(page, column) > 0)
			return 1;
	}
	return 0;
}

static int list_find(uint32_t *found)
{
	const struct nand_info *info = (const struct nand_info *)(SOC_NAND_RECORD + 16);
	uint32_t from = LIST_PAGE, block, page;

	if (!IS_SNIF && !record_kind() && info->half_list)
		from = LIST_HALF;
	for (block = NAND_CIS_BLOCKS; block--;) {
		uint32_t first = block * BLOCK_64;

		if (nand_block_bad(nand_block_of(first)))
			continue;
		for (page = first + from; page < first + BLOCK_64; page++) {
			int kind = list_page(page);

			if (kind > 0) {
				*found = nand_block_of(first);
				return 0;
			}
			if (kind < 0)
				break;
		}
	}
	return -1;
}

static int own_find(uint32_t *other)
{
	uint32_t page;

	for (page = 0; page < SCAN_END; page += SCAN_STEP) {
		int kind = record_read(page, 0);

		if (kind > 0)
			return 0;
		if (!kind && *other == SCAN_END)
			*other = page;
	}
	return -1;
}

int nand_record_find(void)
{
	uint32_t other = SCAN_END, block;
	unsigned int kind = 0;

	for (;;) {
		if (nand.soc_ecc && nand_ecc_use(kind))
			return -1;
		if (!own_find(&other)) {
			nand.own_record = 1;
			record_use();
			return 0;
		}
		if (other != SCAN_END || !nand.soc_ecc || ++kind == NAND_ECC_KINDS)
			break;
	}
	if (!list_find(&block)) {
		record_use();
		nand.list_block = block;
		return 0;
	}
	if (other != SCAN_END && record_read(other, 0) >= 0 &&
	    ((const uint8_t *)SOC_NAND_RECORD)[IS_SNIF ? SNIF_AT + 9 : 17] == GENERIC_ID)
		record_use();
	return -1;
}

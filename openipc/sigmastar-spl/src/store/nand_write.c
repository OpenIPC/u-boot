/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "nand.h"
#include "../../xz/xz_config.h"

#if NAND_WRITES

#define CMD_WREN	0x06
#define CMD_EXECUTE	0x10
#define CMD_ERASE	0xD8
#define PUSH_MAX	7
#define RECORD_LEN	0x200
#define TABLE_LEN	0x800

#define BLOCK_COPY	(NAND_BUF + 0x10000)
#define CHECK		(NAND_BUF + 0x5000)

static int row_command(uint8_t cmd, uint32_t page)
{
	const uint8_t tx[4] = { cmd, page >> 16, page >> 8, page };

	return nand_send(tx, 4) || nand_wait(0);
}

static int write_enable(uint32_t page)
{
	const uint8_t on = CMD_WREN;

	nand_die(page);
	return nand_send(&on, 1);
}

int nand_erase(uint32_t block)
{
	return write_enable(block * nand.pages) || row_command(CMD_ERASE, block * nand.pages);
}

static int push(uint32_t column, uint8_t cmd, const uint8_t *from, uint32_t len)
{
	uint8_t tx[3 + PUSH_MAX];
	uint32_t n;

	for (; len; len -= n, from += n, column += n, cmd = nand.random) {
		n = len < PUSH_MAX ? len : PUSH_MAX;
		tx[0] = cmd;
		tx[1] = column >> 8;
		tx[2] = column;
		memcpy(tx + 3, from, n);
		if (nand_send(tx, 3 + n))
			return -1;
	}
	return 0;
}

int nand_program(uint32_t page, uint32_t column, uint32_t from, uint32_t len)
{
	const uint32_t at = nand_column(page, 1);
	int ret;

	if (write_enable(page))
		return -1;
	if (nand.soc_ecc && column < nand.page) {
		if (nand_ecc_encode(from, column, len))
			return -1;
		ret = push(at, nand.program, (const uint8_t *)NAND_ECC_RAW, nand.page) ||
		      push(at | nand.page, nand.random, (const uint8_t *)NAND_ECC_RAW_SPARE,
			   nand_ecc_spare());
	} else {
		ret = push(at | column, nand.program, (const uint8_t *)from, len);
	}
	return ret || row_command(CMD_EXECUTE, page) ? -1 : 0;
}

void nand_mark_bad(uint32_t block)
{
	const uint8_t mark = 0;

	nand_program(block * nand.pages, nand.page, (uint32_t)&mark, 1);
}

static int same(uint32_t page, uint32_t from, uint32_t len)
{
	return nand_page_read(page, 0, CHECK, len) <= NAND_CORRECTED &&
	       !memcmp((const void *)CHECK, (const void *)from, len);
}

static int block_write(uint32_t block, uint32_t from, uint32_t len)
{
	uint32_t page = block * nand.pages, n;

	if (nand_erase(block))
		return -1;
	for (; len; len -= n, from += n, page++) {
		n = len < nand.page ? len : nand.page;
		if (nand_program(page, 0, from, n) || !same(page, from, n))
			return -1;
	}
	return 0;
}

#if CFG_NAND_TABLE_UPDATE
void nand_record_store(uint32_t found)
{
	int block;

	print("storing the chip's record\r\n");
	for (block = (found - 1) & ~1; block >= 0; block -= 2)
		if (!nand_block_bad(block) &&
		    block_write(block, SOC_NAND_RECORD, RECORD_LEN))
			nand_mark_bad(block);
}

int nand_table_store(uint32_t found)
{
	int block, done = 0;

	for (block = (found - 1) & ~1; block >= 0; block -= 2) {
		uint32_t page = (block + 1) * nand.pages - 1;

		if (nand_block_bad(block) || nand_program(page, 0, SOC_NAND_TABLE, TABLE_LEN))
			continue;
		done += same(page, SOC_NAND_TABLE, TABLE_LEN);
	}
	return done;
}
#endif

#if CFG_NAND_BBT

#define BBT_MAGIC	0x42425448
#define BBT_BLOCKS	0x800
#define BBT_LEN		0x408

/* what the table says of a block, four bits each */
#define BLOCK_FACTORY	0
#define BLOCK_MOVING	1
#define BLOCK_WORN	2
#define BLOCK_NO_SPARE	3
#define BLOCK_GOOD	0xF

static struct {
	uint32_t magic, crc;
	uint8_t state[BBT_BLOCKS / 2];
} *const bbt = (void *)(NAND_BUF + 0x4000);

static uint32_t cis_block, cis_blocks;
static uint8_t has_bbt;

_Static_assert(sizeof(*bbt) == BBT_LEN, "bad block table layout");

static int bbt_good(void)
{
	return bbt->magic == BBT_MAGIC && bbt->crc == xz_crc32(bbt->state, sizeof(bbt->state), 0);
}

static void bbt_set(uint32_t block, unsigned int state)
{
	const unsigned int shift = (block & 1) * 4;

	if (block >= BBT_BLOCKS)
		return;
	bbt->state[block / 2] = (bbt->state[block / 2] & ~(0xF << shift)) | state << shift;
	bbt->crc = xz_crc32(bbt->state, sizeof(bbt->state), 0);
}

/* on page 0 once all is done, on page 1 while a block is being rewritten */
static int bbt_store(int moving)
{
	uint32_t block;

	for (block = cis_block | 1; block < cis_block + cis_blocks; block += 2) {
		if (nand_block_bad(block))
			continue;
		if (moving) {
			if (!nand_program(block * nand.pages + 1, 0, (uint32_t)bbt, BBT_LEN))
				return 0;
		} else if (!block_write(block, (uint32_t)bbt, BBT_LEN)) {
			return 0;
		}
		nand_mark_bad(block);
		bbt_set(block, BLOCK_WORN);
	}
	return -1;
}

void nand_bbt_init(const struct extent *cis)
{
	uint32_t block;

	cis_block = cis->at >> nand.block_shift;
	cis_blocks = cis->size >> nand.block_shift;
	has_bbt = 1;
	for (block = cis_block | 1; block < cis_block + cis_blocks; block += 2) {
		int page;

		for (page = 1; page >= 0; page--)
			if (nand_page_read(block * nand.pages + page, 0, (uint32_t)bbt, BBT_LEN) <=
			    NAND_CORRECTED && bbt_good())
				return;
	}
	print("making a bad block table\r\n");
	memset(bbt->state, 0xFF, sizeof(bbt->state));
	bbt->magic = BBT_MAGIC;
	bbt_set(0, BLOCK_GOOD);
	for (block = 0; block < nand.blocks; block++)
		if (nand_block_bad(block))
			bbt_set(block, BLOCK_FACTORY);
	has_bbt = !bbt_store(0);
}

#if CFG_NAND_SCRUB
static unsigned int bbt_get(uint32_t block)
{
	return block < BBT_BLOCKS ? bbt->state[block / 2] >> (block & 1) * 4 & 0xF : BLOCK_GOOD;
}

static int spare_block(void)
{
	struct extent e = { .name = "BBM" };
	uint32_t block, first;

	if (parts_pni_find(&e, -1))
		return -1;
	first = e.at >> nand.block_shift;
	for (block = (e.at + e.size) >> nand.block_shift; block-- > first;)
		if (!nand_block_bad(block))
			return block;
	return -1;
}

static int spare_write(uint32_t from, uint32_t len)
{
	int block;

	while ((block = spare_block()) >= 0) {
		if (!block_write(block, from, len))
			return 0;
		nand_mark_bad(block);
		if (!nand_block_bad(block))
			break;
		bbt_set(block, BLOCK_WORN);
	}
	return -1;
}

static void worn(uint32_t block)
{
	print("worn block ");
	print_hex(block, 4);
	print("\r\n");
	nand_mark_bad(block);
	bbt_set(block, BLOCK_WORN);
}

/* a rewrite that lost its power goes on from the copy */
void nand_scrub_resume(const struct extent *e)
{
	const uint32_t size = 1 << nand.block_shift;
	uint32_t block;
	int spare;

	if (!has_bbt)
		return;
	for (block = e->at >> nand.block_shift;
	     block < (e->at + e->size) >> nand.block_shift; block++) {
		if (bbt_get(block) != BLOCK_MOVING)
			continue;
		spare = spare_block();
		if (spare < 0 || nand_read(spare << nand.block_shift, size, BLOCK_COPY, size) != size)
			return;
		if (block_write(block, BLOCK_COPY, size)) {
			worn(block);
			if (e->backup != e->copy)
				parts_pni_switch(e);
		} else {
			bbt_set(block, BLOCK_GOOD);
		}
		bbt_store(0);
	}
}

static int block_corrected(uint32_t block, uint32_t len)
{
	uint32_t page;

	for (page = 0; page << nand.page_shift < len; page++)
		if (nand_page_open(block * nand.pages + page) == NAND_CORRECTED)
			return 1;
	return 0;
}

/* len good bytes of the partition are at data */
void nand_scrub(const struct extent *e, uint32_t data, uint32_t len)
{
	const uint32_t size = 1 << nand.block_shift, end = (e->at + e->size) >> nand.block_shift;
	uint32_t block, n;
	int moved = 0, changed = 0;

	if (!has_bbt || nand.soc_ecc)
		return;
	for (block = e->at >> nand.block_shift; len && block < end; block++) {
		if (nand_block_bad(block))
			continue;
		n = len < size ? len : size;
		if (!moved && (!block_corrected(block, n) || bbt_get(block) == BLOCK_NO_SPARE)) {
			data += n;
			len -= n;
			continue;
		}
		changed = 1;
		if (!moved) {
			memset((void *)BLOCK_COPY, 0xFF, size);
			memcpy((void *)BLOCK_COPY, (const void *)data, n);
			if (spare_write(BLOCK_COPY, size)) {
				bbt_set(block, BLOCK_NO_SPARE);
				data += n;
				len -= n;
				continue;
			}
			bbt_set(block, BLOCK_MOVING);
			if (bbt_store(1))
				return;
		}
		if (block_write(block, data, n)) {
			worn(block);
			moved = 1;
			continue;
		}
		bbt_set(block, BLOCK_GOOD);
		data += n;
		len -= n;
	}
	if (len && e->backup != e->copy)
		parts_pni_switch(e);
	if (changed)
		bbt_store(0);
}

/* the changed partition table goes to the last page of the blocks that had it */
void nand_table_replace(void)
{
	const uint32_t size = 1 << nand.block_shift, last = BLOCK_COPY + size - nand.page;
	int block;
	uint32_t page;

	for (block = NAND_CIS_BLOCKS - 2; block >= 0; block -= 2) {
		if (nand_block_bad(block))
			continue;
		for (page = 0; page < nand.pages; page++)
			if (nand_page_read(block * nand.pages + page, 0,
					   BLOCK_COPY + (page << nand.page_shift), nand.page) >
			    NAND_CORRECTED)
				break;
		if (page < nand.pages || memcmp((const void *)last, "SSTARSEMICIS0001", 16))
			continue;
		memcpy((void *)last, (const void *)SOC_NAND_TABLE, TABLE_LEN);
		if (nand_erase(block))
			page = 0;
		else
			for (page = 0; page < nand.pages; page++) {
				const uint32_t at = BLOCK_COPY + (page << nand.page_shift);
				const uint32_t *w = (const uint32_t *)at;
				uint32_t i;

				for (i = 0; i < nand.page / 4 && w[i] == ~0u; i++)
					;
				if (i < nand.page / 4 &&
				    (nand_program(block * nand.pages + page, 0, at, nand.page) ||
				     !same(block * nand.pages + page, at, nand.page)))
					break;
			}
		if (page < nand.pages)
			nand_mark_bad(block);
	}
}
#endif
#endif
#endif

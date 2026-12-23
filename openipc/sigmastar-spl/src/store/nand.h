/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef NAND_H
#define NAND_H

#include <stdint.h>
#include "ipl.h"
#include "regs.h"

/* unlock, quad reads and clock from the chip's record */
#ifndef CFG_NAND_TABLE
#define CFG_NAND_TABLE		1
#endif
/* read runs of pages in one command where the chip can */
#ifndef CFG_NAND_CONTINUOUS
#define CFG_NAND_CONTINUOUS	0
#endif
/* bad block table: use it, build it. ERASES AND WRITES FLASH */
#ifndef CFG_NAND_BBT
#define CFG_NAND_BBT		0
#endif
/* store the chip's record and the adjusted partition table. ERASES AND WRITES FLASH */
#ifndef CFG_NAND_TABLE_UPDATE
#define CFG_NAND_TABLE_UPDATE	0
#endif
/* rewrite blocks that needed much correction. ERASES AND WRITES FLASH */
#ifndef CFG_NAND_SCRUB
#define CFG_NAND_SCRUB		0
#endif
#if CFG_NAND_SCRUB && !CFG_NAND_BBT
#error CFG_NAND_SCRUB needs CFG_NAND_BBT
#endif
#define NAND_WRITES	(CFG_NAND_BBT || CFG_NAND_TABLE_UPDATE || CFG_NAND_SCRUB)

/* where the partition table is and what it looks like */
#define NAND_PARTS_OLD	0	/* page 1 of even blocks: numbered types, block counts */
#define NAND_PARTS_SNI	1	/* page 1 of odd blocks, last page of even ones once adjusted */
#define NAND_PARTS_SNIF	2	/* any of the first pages of even blocks */

#ifndef SOC_NAND_PARTS
#define SOC_NAND_PARTS	NAND_PARTS_OLD
#endif
#if NAND_WRITES && SOC_NAND_PARTS != NAND_PARTS_SNI
#error this partition table is only read
#endif
/* the DMA has registers for the upper address bits */
#ifndef SOC_NAND_LONG_DMA
#define SOC_NAND_LONG_DMA	(SOC_NAND_PARTS != NAND_PARTS_OLD)
#endif
/* chip select by QSPI.0A, not by the FSP */
#ifndef SOC_NAND_SOFT_CS
#define SOC_NAND_SOFT_CS	0
#endif
/* chip record and partition table, where the vendor's next stage looks for them */
#ifndef SOC_NAND_RECORD
#define SOC_NAND_RECORD	0xA0010000u
#endif
#ifndef SOC_NAND_TABLE
#define SOC_NAND_TABLE	0xA0010A00u
#endif
/* first blocks and their backups, without a partition table */
#ifndef SOC_NAND_UBOOT
#define SOC_NAND_UBOOT	22
#define SOC_NAND_UBOOT2	25
#endif
/* the chip's record may name U-Boot's block, its backup being this many further */
#ifndef SOC_NAND_HINT
#define SOC_NAND_HINT	0
#endif
#ifndef SOC_NAND_CUST
#define SOC_NAND_CUST	16
#define SOC_NAND_CUST2	19
#endif

#define NAND_CIS_BLOCKS	10
#define NAND_PAGE_MAX	0x1000
#define NAND_BUF	0x23C20000u

/* results of a page read, as the vendor orders them: below 2 the data is good */
#define NAND_OK		0
#define NAND_CORRECTED	1
#define NAND_BAD_DATA	2
#define NAND_TIMEOUT	6
#define NAND_NO_CHIP	8

struct nand_op {
	uint8_t cmd;
	uint32_t addr;
	uint8_t addr_len, dummy;
	uint16_t len, value;
};

struct nand_info {
	uint8_t id_len, id[15];
	uint16_t spare, page, pages, blocks, sector;
	uint8_t planes, wrap, no_dma, mhz;
	uint8_t uboot, bl0, bl1, half_list, backups, backup_step;
};

#define NAND_ALL_LOCK		0x0002
#define NAND_NEED_QE		0x0020
#define NAND_MULTI_DIES		0x0040
#define NAND_PLANE_SELECT	0x0100

#define NAND_RUN_BUF0		1
#define NAND_RUN_CACHE		2
#define NAND_RUN_BLOCK		3

#define NAND_RUN_BUSY_READ	0x02
#define NAND_RUN_BUSY_NEXT	0x04
#define NAND_RUN_RESET		0x08

#define NAND_ECC_THRESHOLD	0x01
#define NAND_ECC_BITFLIP	0x02
#define NAND_ECC_RESERVED_BAD	0x80

struct nand_profile {
	uint16_t flags;
	uint32_t busy_us;
	struct nand_op ecc_on, otp_lock, otp_on;
	uint32_t die_size;
	struct nand_op die;
	struct nand_op complement, top_bottom, blocks, srp0, srp1;
	struct nand_op quad, read, program, random;
	uint8_t run;
	struct nand_op run_next, run_last, run_busy;
	uint8_t run_flags;
	struct {
		uint8_t on, type, mask, bad, reserved, limit, mode, spare[31];
		struct nand_op flips, threshold;
	} ecc;
	struct nand_op read_id;
	uint8_t set[6];
	uint8_t spare[2];
};

_Static_assert(sizeof(struct nand_info) == 0x24, "chip record layout");
_Static_assert(__builtin_offsetof(struct nand_profile, die_size) == 0x38, "chip record layout");
_Static_assert(__builtin_offsetof(struct nand_profile, quad) == 0x9C, "chip record layout");
_Static_assert(__builtin_offsetof(struct nand_profile, run_busy) == 0x100, "chip record layout");
_Static_assert(__builtin_offsetof(struct nand_profile, ecc.flips) == 0x13C, "chip record layout");
_Static_assert(__builtin_offsetof(struct nand_profile, set) == 0x16C, "chip record layout");

struct nand {
	const struct nand_info *info;		/* 0: not in any table */
	const struct nand_profile *more;	/* 0: an old, short record */
	uint8_t id[8];
	uint16_t page, pages, spare, blocks;
	uint8_t page_shift, block_shift;	/* log2 of page and of the block's bytes */
	uint8_t planes, dies, die, soc_ecc;
	uint8_t read, dummy, program, random;
	uint8_t no_dma, corrected, own_record, list_block;
	uint32_t busy_us;
};

extern struct nand nand;
struct store;
extern const struct store nand_store;

static inline uint32_t nand_block_of(uint32_t page)
{
	return page >> (nand.block_shift - nand.page_shift);
}

void soc_nand_setup(void);
void soc_nand_clock(uint8_t mhz);
int soc_nand_ecc(void);

int nand_send(const uint8_t *tx, uint32_t n);
int nand_feature(uint8_t reg, uint8_t *v);
int nand_feature_set(uint8_t reg, uint8_t v);
int nand_feature_change(const struct nand_op *f, int set);
int nand_wait(uint8_t *status);
void nand_die(uint32_t page);
uint32_t nand_column(uint32_t page, int writing);
int nand_page_open(uint32_t page);
int nand_cache_read(uint32_t column, uint32_t to, uint32_t len);
int nand_page_read(uint32_t page, uint32_t column, uint32_t to, uint32_t len);
int nand_block_bad(uint32_t block);
uint32_t nand_read(uint32_t at, uint32_t limit, uint32_t to, uint32_t len);
void nand_setup_by_record(void);

int nand_record_find(void);
void nand_geometry(const struct nand_info *info);

int nand_ecc_use(unsigned int n);
int nand_ecc_read(uint32_t page, uint32_t column, uint32_t to, uint32_t len);
int nand_ecc_encode(uint32_t from, uint32_t column, uint32_t len);
uint32_t nand_ecc_spare(void);
#define NAND_ECC_KINDS		6
#define NAND_ECC_RAW		NAND_BUF
#define NAND_ECC_RAW_SPARE	(NAND_BUF + NAND_PAGE_MAX)

struct extent;
int parts_pni_find(struct extent *e, int copy);
void parts_pni_switch(const struct extent *e);

/* only with one of the options that write */
int nand_erase(uint32_t block);
int nand_program(uint32_t page, uint32_t column, uint32_t from, uint32_t len);
void nand_mark_bad(uint32_t block);
/* into the even blocks below the one it was found in: what is above may be a boot image */
void nand_record_store(uint32_t found);
int nand_table_store(uint32_t found);
void nand_table_replace(void);
void nand_bbt_init(const struct extent *cis);
void nand_scrub(const struct extent *e, uint32_t data, uint32_t len);
void nand_scrub_resume(const struct extent *e);

#endif

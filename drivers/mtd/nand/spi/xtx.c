// SPDX-License-Identifier: GPL-2.0
/*
 * XTX SPI NAND: the XT26G02C, the 256 MiB part of the Ebaina
 * EB-RV1126-BC-191 (RV1126).
 *
 * From the XT26G02C datasheet (Rev 1.8): READ ID is 9Fh, an address byte,
 * then 0Bh 12h; 2048 + 128 byte pages, 64 pages a block, 2048 blocks. The
 * on-die ECC is always on (B0h ECC_EN is ignored) and corrects 8 bits per
 * 512 + 16 bytes. The status register's ECCS[3:0] (C0h bits 7:4) counts
 * the corrected bits, 0 to 8, and 1111b means uncorrectable. Spare bytes
 * 0x40-0x73 hold the parity; 0x00-0x3f and 0x74-0x7f are the user's.
 */

#ifndef __UBOOT__
#include <linux/device.h>
#include <linux/kernel.h>
#endif
#include <linux/mtd/spinand.h>

#define SPINAND_MFR_XTX			0x0B

#define XT26GXXC_STATUS_ECC_SHIFT	4
#define XT26GXXC_STATUS_ECC_UNCOR	0xf

/* The x2/x4 output reads only: the datasheet gives no dummy count for the
 * dual and quad I/O ones */
static SPINAND_OP_VARIANTS(read_cache_variants,
		SPINAND_PAGE_READ_FROM_CACHE_X4_OP(0, 1, NULL, 0),
		SPINAND_PAGE_READ_FROM_CACHE_X2_OP(0, 1, NULL, 0),
		SPINAND_PAGE_READ_FROM_CACHE_OP(true, 0, 1, NULL, 0),
		SPINAND_PAGE_READ_FROM_CACHE_OP(false, 0, 1, NULL, 0));

static SPINAND_OP_VARIANTS(write_cache_variants,
		SPINAND_PROG_LOAD_X4(true, 0, NULL, 0),
		SPINAND_PROG_LOAD(true, 0, NULL, 0));

static SPINAND_OP_VARIANTS(update_cache_variants,
		SPINAND_PROG_LOAD_X4(false, 0, NULL, 0),
		SPINAND_PROG_LOAD(false, 0, NULL, 0));

static int xt26gxxc_ooblayout_ecc(struct mtd_info *mtd, int section,
				  struct mtd_oob_region *region)
{
	if (section)
		return -ERANGE;

	region->offset = 64;
	region->length = 52;

	return 0;
}

static int xt26gxxc_ooblayout_free(struct mtd_info *mtd, int section,
				   struct mtd_oob_region *region)
{
	switch (section) {
	case 0:
		/* byte 0 is the bad block marker */
		region->offset = 2;
		region->length = 62;
		return 0;
	case 1:
		/* the user bytes after the parity, which the ECC does not cover */
		region->offset = 116;
		region->length = 12;
		return 0;
	default:
		return -ERANGE;
	}
}

static const struct mtd_ooblayout_ops xt26gxxc_ooblayout = {
	.ecc = xt26gxxc_ooblayout_ecc,
	.rfree = xt26gxxc_ooblayout_free,
};

static int xt26gxxc_ecc_get_status(struct spinand_device *spinand, u8 status)
{
	u8 eccs = status >> XT26GXXC_STATUS_ECC_SHIFT;

	if (eccs == XT26GXXC_STATUS_ECC_UNCOR)
		return -EBADMSG;
	if (eccs > 8)
		return -EINVAL;

	return eccs;
}

static const struct spinand_info xtx_spinand_table[] = {
	SPINAND_INFO("XT26G02C", 0x12,
		     NAND_MEMORG(1, 2048, 128, 64, 2048, 1, 1, 1),
		     NAND_ECCREQ(8, 512),
		     SPINAND_INFO_OP_VARIANTS(&read_cache_variants,
					      &write_cache_variants,
					      &update_cache_variants),
		     SPINAND_HAS_QE_BIT,
		     SPINAND_ECCINFO(&xt26gxxc_ooblayout,
				     xt26gxxc_ecc_get_status)),
};

static int xtx_spinand_detect(struct spinand_device *spinand)
{
	u8 *id = spinand->id.data;
	int ret;

	/* READ ID takes an address byte before the IDs, so id[0] is dummy */
	if (id[1] != SPINAND_MFR_XTX)
		return 0;

	ret = spinand_match_and_init(spinand, xtx_spinand_table,
				     ARRAY_SIZE(xtx_spinand_table), id[2]);
	if (ret)
		return ret;

	return 1;
}

static const struct spinand_manufacturer_ops xtx_spinand_manuf_ops = {
	.detect = xtx_spinand_detect,
};

const struct spinand_manufacturer xtx_spinand_manufacturer = {
	.id = SPINAND_MFR_XTX,
	.name = "XTX",
	.ops = &xtx_spinand_manuf_ops,
};

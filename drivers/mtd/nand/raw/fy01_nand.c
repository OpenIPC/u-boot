// SPDX-License-Identifier: GPL-2.0+
/*
 * SPI NAND on Molchip FY01's flash controller, with the controller's ECC.
 *
 * The mask ROM, the first stage and the kernel's driver read pages with the
 * controller's BCH, 8 bits in 1 KiB, and the chip's own ECC off: so does
 * this one, which is why it is a raw NAND driver and not an SPI bus for
 * mainline's spi-nand, whose ECC is the chip's.
 *
 * Each KiB of a page has 32 bytes of the spare area: 18 of the user's, the
 * first of them the bad block mark, then 14 of ECC. Chips with 128 spare
 * bytes a page leave the other 64 alone.
 *
 * Written from the MC6630 SDK's U-Boot, drivers/mtd/nand/mc_spi_nfc.c.
 */

#include <common.h>
#include <nand.h>
#include <time.h>
#include <asm/io.h>
#include <asm/arch/fy01.h>
#include <linux/bitops.h>
#include <linux/err.h>
#include <linux/iopoll.h>
#include <linux/log2.h>
#include <linux/mtd/rawnand.h>
#include <linux/sizes.h>
#include "openipc-spinand.h"

#define NFC_BASE		0x1f000000
#define NFC_CTRLR0		0x00
#define  NFC_CTRLR0_MODE3_8BIT	0xc7
#define NFC_SSIENR		0x08
#define NFC_SER			0x10
#define NFC_BAUDR		0x14
#define NFC_IMR			0x2c
#define NFC_ISR			0x30
#define  NFC_DONE		BIT(5)
#define NFC_ICR			0x48		/* reading it clears ISR */
#define NFC_RX_SAMPLE_DLY	0xf0
#define NFC_CCFGR		0xf4
#define NFC_TIMCR		0xfc
#define NFC_CMD_MODE		0x100
#define  NFC_MODE_WRITE		BIT(0)
#define  NFC_MODE_READ		BIT(1)
#define  NFC_MODE_ECC		BIT(2)		/* 8 bits in 1 KiB */
#define  NFC_MODE_DATA		(1 << 3)
#define  NFC_MODE_DATA_SPARE	(2 << 3)
#define NFC_START		0x104
#define NFC_CMD_SET0		0x108
#define NFC_CMD_SET1		0x10c
#define NFC_CMD_SET2		0x110
#define NFC_ECC_INFO		0x114
#define NFC_SPARE		0xf00		/* 64 bytes for each KiB */
#define NFC_DATA		0x1000

#define PAGE_BYTES		2048
#define SPARE_BYTES		64
#define STEPS			2
#define STEP_SPARE		(SPARE_BYTES / STEPS)
#define ECC_BYTES		14
#define ECC_POS			(STEP_SPARE - ECC_BYTES)

#define CMD_WRITE_ENABLE	0x06
#define CMD_GET_FEATURE		0x0f
#define CMD_SET_FEATURE		0x1f
#define CMD_LOAD		0x02
#define CMD_EXECUTE		0x10
#define CMD_PAGE_READ		0x13
#define CMD_CACHE_READ		0x03
#define CMD_READ_ID		0x9f
#define CMD_ERASE		0xd8
#define CMD_RESET		0xff

#define REG_LOCK		0xa0
#define REG_CFG			0xb0
#define  CFG_ECC		BIT(4)
#define  CFG_OTP		BIT(6)
#define  CFG_WINBOND_BUF	BIT(3)
#define REG_STATUS		0xc0
#define  STATUS_BUSY		BIT(0)
#define  STATUS_E_FAIL		BIT(2)
#define  STATUS_P_FAIL		BIT(3)

struct fy01_nand {
	struct nand_chip chip;
	const struct openipc_spinand *part;
	struct openipc_spinand onfi;
	int page;
	uint pos;		/* read_byte's place in buf */
	u8 buf[8];
	u8 status;		/* of the last program or erase */
};

static struct fy01_nand fy01_nand;

static void __iomem *const nfc = (void __iomem *)NFC_BASE;

/* addr: up to three bytes, the first to go out lowest */
static int nfc_run(u32 mode, u8 opcode, u32 addr, uint naddr, uint len,
		   uint spare)
{
	u32 v;
	int ret;

	writel(mode, nfc + NFC_CMD_MODE);
	writel(naddr | (len ? (len - 1) << 16 : 0) |
	       (spare ? (spare - 1) << 8 : 0), nfc + NFC_CMD_SET0);
	writel(opcode | addr << 8, nfc + NFC_CMD_SET1);
	writel(mode & NFC_MODE_ECC ? ECC_POS << 16 | ECC_POS << 24 : 0,
	       nfc + NFC_CMD_SET2);
	writel(1, nfc + NFC_START);
	ret = readl_poll_timeout(nfc + NFC_ISR, v, v & NFC_DONE, 1000000);
	readl(nfc + NFC_ICR);
	if (ret)
		printf("nand: command %02x timed out\n", opcode);
	return ret;
}

static u8 nfc_get_feature(u8 reg)
{
	if (nfc_run(NFC_MODE_READ | NFC_MODE_DATA, CMD_GET_FEATURE, reg, 1, 1, 0))
		return 0xff;
	return readl(nfc + NFC_DATA);
}

static void nfc_set_feature(u8 reg, u8 val)
{
	writel(val, nfc + NFC_DATA);
	nfc_run(NFC_MODE_WRITE | NFC_MODE_DATA, CMD_SET_FEATURE, reg, 1, 1, 0);
}

/* The chip's status once it is ready, or -ETIMEDOUT */
static int nfc_wait(void)
{
	ulong start = get_timer(0);
	u8 status;

	do {
		status = nfc_get_feature(REG_STATUS);
		if (!(status & STATUS_BUSY))
			return status;
	} while (get_timer(start) < 400);
	printf("nand: busy\n");
	return -ETIMEDOUT;
}

static u32 row(int page)
{
	return (page >> 16 & 0xff) | (page & 0xff00) | (page & 0xff) << 16;
}

/* Two-plane chips take the plane, the block's low bit, in the column */
static u32 column(int page)
{
	if (fy01_nand.part->planes > 1 && page / fy01_nand.part->ppb & 1)
		return 0x10;
	return 0;
}

static void copy_from(void *to, uint offset, uint len)
{
	uint i;
	u32 v;

	for (i = 0; i < len; i += 4) {
		v = readl(nfc + offset + i);
		memcpy(to + i, &v, 4);
	}
}

static void copy_to(uint offset, const void *from, uint len)
{
	uint i;
	u32 v = 0xffffffff;

	for (i = 0; i < len; i += 4) {
		if (from)
			memcpy(&v, from + i, 4);
		writel(v, nfc + offset + i);
	}
}

static void copy_spare_from(u8 *oob)
{
	int i;

	for (i = 0; i < STEPS; i++)
		copy_from(oob + i * STEP_SPARE, NFC_SPARE + i * 64, STEP_SPARE);
}

static void copy_spare_to(const u8 *oob)
{
	int i;

	for (i = 0; i < STEPS; i++)
		copy_to(NFC_SPARE + i * 64, oob ? oob + i * STEP_SPARE : NULL,
			STEP_SPARE);
}

/* A page into the controller's buffers */
static int page_load(int page, u32 ecc)
{
	int ret;

	ret = nfc_run(NFC_MODE_WRITE, CMD_PAGE_READ, row(page), 3, 0, 0);
	if (ret)
		return ret;
	ret = nfc_wait();
	if (ret < 0)
		return ret;
	return nfc_run(NFC_MODE_READ | NFC_MODE_DATA_SPARE | ecc,
		       CMD_CACHE_READ, column(page), 3, PAGE_BYTES, STEP_SPARE);
}

/* The controller's buffers into a page. The status is for waitfunc() */
static int page_store(int page, u32 ecc)
{
	int ret;

	ret = nfc_run(NFC_MODE_WRITE, CMD_WRITE_ENABLE, 0, 0, 0, 0);
	if (!ret)
		ret = nfc_run(NFC_MODE_WRITE | NFC_MODE_DATA_SPARE | ecc,
			      CMD_LOAD, column(page), 2, PAGE_BYTES, STEP_SPARE);
	if (!ret)
		ret = nfc_run(NFC_MODE_WRITE, CMD_EXECUTE, row(page), 3, 0, 0);
	if (!ret)
		ret = nfc_wait();
	fy01_nand.status = ret < 0 ? STATUS_P_FAIL : ret & STATUS_P_FAIL;
	return ret < 0 ? ret : 0;
}

static int fy01_nand_read_page(struct mtd_info *mtd, struct nand_chip *chip,
			       u8 *buf, int oob_required, int page)
{
	uint max = 0, i, n;
	u32 info;
	int ret;

	ret = page_load(page, NFC_MODE_ECC);
	if (ret)
		return ret;
	info = readl(nfc + NFC_ECC_INFO);
	copy_from(buf, NFC_DATA, PAGE_BYTES);
	copy_spare_from(chip->oob_poi);

	for (i = 0; i < STEPS; i++) {
		if ((info >> 2 * i & 3) == 2) {
			/* An erased page has no valid ECC either */
			ret = nand_check_erased_ecc_chunk(buf + i * SZ_1K, SZ_1K,
							  chip->oob_poi + i * STEP_SPARE,
							  STEP_SPARE, NULL, 0,
							  chip->ecc.strength);
			if (ret < 0) {
				mtd->ecc_stats.failed++;
				continue;
			}
			n = ret;
		} else {
			n = info >> (8 + 5 * i) & 0x1f;
		}
		mtd->ecc_stats.corrected += n;
		max = max(max, n);
	}
	return max;
}

static int fy01_nand_read_page_raw(struct mtd_info *mtd, struct nand_chip *chip,
				   u8 *buf, int oob_required, int page)
{
	int ret = page_load(page, 0);

	if (ret)
		return ret;
	copy_from(buf, NFC_DATA, PAGE_BYTES);
	copy_spare_from(chip->oob_poi);
	return 0;
}

static int fy01_nand_write_page(struct mtd_info *mtd, struct nand_chip *chip,
				const u8 *buf, int oob_required, int page)
{
	copy_to(NFC_DATA, buf, PAGE_BYTES);
	copy_spare_to(oob_required ? chip->oob_poi : NULL);
	return page_store(page, NFC_MODE_ECC);
}

static int fy01_nand_write_page_raw(struct mtd_info *mtd,
				    struct nand_chip *chip, const u8 *buf,
				    int oob_required, int page)
{
	copy_to(NFC_DATA, buf, PAGE_BYTES);
	copy_spare_to(oob_required ? chip->oob_poi : NULL);
	return page_store(page, 0);
}

/* The spare area alone, as it is: bad block marks */
static int fy01_nand_read_oob(struct mtd_info *mtd, struct nand_chip *chip,
			      int page)
{
	int ret = page_load(page, 0);

	if (!ret)
		copy_spare_from(chip->oob_poi);
	return ret;
}

static int fy01_nand_write_oob(struct mtd_info *mtd, struct nand_chip *chip,
			       int page)
{
	copy_to(NFC_DATA, NULL, PAGE_BYTES);
	copy_spare_to(chip->oob_poi);
	if (page_store(page, 0) || fy01_nand.status)
		return -EIO;
	return 0;
}

/*
 * After each reset, for some chips have their settings back then: writable,
 * the ECC off, for it is the controller's, and on Winbond the buffered read
 * that a page's address in the cache needs.
 */
static void nfc_setup_chip(void)
{
	u8 cfg;

	nfc_set_feature(REG_LOCK, 0);
	cfg = nfc_get_feature(REG_CFG) & ~CFG_ECC;
	if (fy01_nand.part && fy01_nand.part->id[0] == 0xef)
		cfg |= CFG_WINBOND_BUF;
	nfc_set_feature(REG_CFG, cfg);
}

static void fy01_nand_cmdfunc(struct mtd_info *mtd, unsigned int command,
			      int col, int page)
{
	struct fy01_nand *nand = &fy01_nand;
	u32 v;
	int ret;

	nand->pos = 0;
	switch (command) {
	case NAND_CMD_RESET:
		nfc_run(NFC_MODE_WRITE, CMD_RESET, 0, 0, 0, 0);
		udelay(1000);
		nfc_wait();
		nfc_setup_chip();
		break;
	case NAND_CMD_READID:
		memset(nand->buf, 0, sizeof(nand->buf));
		if (col)
			break;		/* no ONFI or JEDEC signature */
		/* A dummy byte first */
		nfc_run(NFC_MODE_READ | NFC_MODE_DATA, CMD_READ_ID, 0, 1, 8, 0);
		copy_from(nand->buf, NFC_DATA, 8);
		break;
	case NAND_CMD_STATUS:
		nand->buf[0] = NAND_STATUS_READY | NAND_STATUS_WP |
			       (nand->status ? NAND_STATUS_FAIL : 0);
		break;
	case NAND_CMD_READOOB:
		/* For the bad block mark, by read_byte() */
		if (page_load(page, 0))
			v = 0xffffffff;
		else
			v = readl(nfc + NFC_SPARE);
		memcpy(nand->buf, &v, 4);
		nand->pos = col;
		break;
	case NAND_CMD_ERASE1:
		nand->status = STATUS_E_FAIL;
		if (nfc_run(NFC_MODE_WRITE, CMD_WRITE_ENABLE, 0, 0, 0, 0) ||
		    nfc_run(NFC_MODE_WRITE, CMD_ERASE, row(page), 3, 0, 0))
			break;
		ret = nfc_wait();
		if (ret >= 0)
			nand->status = ret & STATUS_E_FAIL;
		break;
	case NAND_CMD_SEQIN:
		nand->status = 0;
		break;
	default:
		/* The page functions do the rest */
		break;
	}
}

static u8 fy01_nand_read_byte(struct mtd_info *mtd)
{
	struct fy01_nand *nand = &fy01_nand;

	return nand->pos < sizeof(nand->buf) ? nand->buf[nand->pos++] : 0xff;
}

static void fy01_nand_read_buf(struct mtd_info *mtd, u8 *buf, int len)
{
	while (len--)
		*buf++ = fy01_nand_read_byte(mtd);
}

static void fy01_nand_write_buf(struct mtd_info *mtd, const u8 *buf, int len)
{
}

static void fy01_nand_select_chip(struct mtd_info *mtd, int chip)
{
}

static int fy01_nand_waitfunc(struct mtd_info *mtd, struct nand_chip *chip)
{
	return NAND_STATUS_READY |
	       (fy01_nand.status ? NAND_STATUS_FAIL : 0);
}

static struct nand_ecclayout fy01_nand_layout = {
	.eccbytes = STEPS * ECC_BYTES,
	.eccpos = {
		18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
		50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63,
	},
	.oobfree = { { 2, ECC_POS - 2 }, { STEP_SPARE, ECC_POS } },
};

static void nfc_init(void)
{
	fy_spic_init();
	writel(0, nfc + NFC_SSIENR);
	writel(NFC_CTRLR0_MODE3_8BIT, nfc + NFC_CTRLR0);
	writel(NFC_DONE, nfc + NFC_IMR);
	writel(0, nfc + NFC_RX_SAMPLE_DLY);
	writel(0, nfc + NFC_TIMCR);
	writel(0, nfc + NFC_CCFGR);
	writel(1, nfc + NFC_SER);
	writel(2, nfc + NFC_BAUDR);		/* 45.7 MHz */
	writel(1, nfc + NFC_SSIENR);
}

/*
 * The part, of those with 2 KiB pages in 128 KiB blocks. The longest ID that
 * matches: the third byte tells a W25N512GV from a W25N01GV.
 */
static const struct openipc_spinand *fy01_nand_identify(const u8 *id)
{
	const struct openipc_spinand *p, *best = NULL;
	uint i;

	for (i = 0; i < ARRAY_SIZE(openipc_spinand_ids); i++) {
		p = &openipc_spinand_ids[i];
		if (!memcmp(p->id, id, p->id_len) &&
		    p->page == PAGE_BYTES && p->ppb == 64 &&
		    (!best || p->id_len > best->id_len))
			best = p;
	}
	return best;
}

/* A part in no table: its ONFI parameter page, page 1 of the OTP area */
static const struct openipc_spinand *fy01_nand_onfi(void)
{
	struct openipc_spinand *part = &fy01_nand.onfi;
	u8 buf[3 * 256] __aligned(4);
	u8 cfg = nfc_get_feature(REG_CFG);
	int ret;

	nfc_set_feature(REG_CFG, (cfg | CFG_OTP) & ~CFG_ECC);
	ret = nfc_run(NFC_MODE_WRITE, CMD_PAGE_READ, row(1), 3, 0, 0);
	if (!ret)
		ret = nfc_wait();
	if (ret >= 0)
		ret = nfc_run(NFC_MODE_READ | NFC_MODE_DATA, CMD_CACHE_READ, 0,
			      3, sizeof(buf), 0);
	if (!ret)
		copy_from(buf, NFC_DATA, sizeof(buf));
	nfc_set_feature(REG_CFG, cfg);

	if (ret || openipc_spinand_onfi(buf, sizeof(buf), part))
		return NULL;
	if (part->page != PAGE_BYTES || part->ppb != 64 ||
	    part->oob < SPARE_BYTES || !is_power_of_2(part->blocks))
		return NULL;
	return part;
}

void board_nand_init(void)
{
	struct nand_chip *chip = &fy01_nand.chip;
	struct mtd_info *mtd = nand_to_mtd(chip);
	struct nand_flash_dev ids[2] = { };
	u8 id[5];

	if (!(readl(FY_STRAP) & FY_STRAP_NAND)) {
		printf("strapped for NOR\n");
		return;
	}
	nfc_init();
	fy01_nand_cmdfunc(mtd, NAND_CMD_RESET, -1, -1);
	fy01_nand_cmdfunc(mtd, NAND_CMD_READID, 0, -1);
	memcpy(id, fy01_nand.buf, sizeof(id));
	fy01_nand.part = fy01_nand_identify(id);
	if (!fy01_nand.part && id[0] != 0x00 && id[0] != 0xff) {
		fy01_nand.part = fy01_nand_onfi();
		if (fy01_nand.part)
			printf("SPI NAND %02x %02x from its ONFI parameter page, ",
			       id[0], id[1]);
	}
	if (!fy01_nand.part) {
		printf("SPI NAND %02x %02x %02x is not known\n",
		       id[0], id[1], id[2]);
		return;
	}
	ids[0].name = (char *)fy01_nand.part->name;
	memcpy(ids[0].id, id, 2);
	ids[0].id_len = 2;
	ids[0].pagesize = PAGE_BYTES;
	ids[0].chipsize = fy01_nand.part->blocks / 8;	/* MiB */
	ids[0].erasesize = SZ_128K;
	ids[0].oobsize = SPARE_BYTES;

	chip->cmdfunc = fy01_nand_cmdfunc;
	chip->read_byte = fy01_nand_read_byte;
	chip->read_buf = fy01_nand_read_buf;
	chip->write_buf = fy01_nand_write_buf;
	chip->select_chip = fy01_nand_select_chip;
	chip->waitfunc = fy01_nand_waitfunc;
	/* The marks are read as they are needed, as the kernel does: no table */
	chip->options = NAND_SKIP_BBTSCAN | NAND_NO_SUBPAGE_WRITE;
	if (nand_scan_ident(mtd, 1, ids))
		return;

	chip->ecc.mode = NAND_ECC_HW;
	chip->ecc.size = SZ_1K;
	chip->ecc.bytes = ECC_BYTES;
	chip->ecc.strength = 8;
	chip->ecc.layout = &fy01_nand_layout;
	chip->ecc.read_page = fy01_nand_read_page;
	chip->ecc.read_page_raw = fy01_nand_read_page_raw;
	chip->ecc.write_page = fy01_nand_write_page;
	chip->ecc.write_page_raw = fy01_nand_write_page_raw;
	chip->ecc.read_oob = fy01_nand_read_oob;
	chip->ecc.write_oob = fy01_nand_write_oob;
	if (nand_scan_tail(mtd))
		return;
	nand_register(0, mtd);
}

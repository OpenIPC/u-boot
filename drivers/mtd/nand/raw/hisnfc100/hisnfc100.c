/*
 * Copyright (c) 2016 HiSilicon Technologies Co., Ltd.
 *
 * This program is free software; you can redistribute  it and/or modify it
 * under  the terms of  the GNU General Public License as published by the
 * Free Software Foundation;  either version 2 of the  License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include <common.h>
#include <nand.h>
#include <asm/io.h>
#include <cpu_func.h>
#include <errno.h>
#include <malloc.h>
#include <match_table.h>
#include <linux/delay.h>
#include "hisnfc100.h"

#ifdef CONFIG_HI3516A
#include "hisnfc100_hi3516a.c"
#endif

#define DEBUG_ERASE	0
#define DEBUG_WRITE	0
#define DEBUG_READ	0

static struct hisnfc_host snfc_host = {
	.chip = NULL,
};

/*****************************************************************************/
static void nand_register_dump(void)
{
	int ix;
	unsigned int regbase = CONFIG_HISNFC100_REG_BASE_ADDRESS;

	printf("Register dump:");
	for (ix = 0; ix <= 0x98; ix += 0x04) {
		if (!(ix & 0x0F))
			printf("\n0x%08X: ", (regbase + ix));
		printf("%08X ", readl(regbase + ix));
	}
	printf("\n");
}

/*****************************************************************************/
static void hisnfc100_dma_sync(struct hisnfc_host *host, int to_device)
{
#ifndef CONFIG_SYS_DCACHE_OFF
	unsigned long len = ALIGN(host->pagesize + host->oobsize,
				  ARCH_DMA_MINALIGN);

	if (to_device)
		flush_dcache_range(host->dma_buffer, host->dma_buffer + len);
	else
		invalidate_dcache_range(host->dma_buffer,
					host->dma_buffer + len);
#endif
}

/*****************************************************************************/
static void hisnfc100_set_page_addr(struct hisnfc_host *host,
				    unsigned addr_of)
{
	unsigned char pages_per_block_shift;
	unsigned val, block_num, block_num_h, page_num;
	struct nand_chip *chip = host->chip;

	pages_per_block_shift = chip->phys_erase_shift - chip->page_shift;
	block_num = host->addr_value[1] >> pages_per_block_shift;
	block_num_h = block_num >> REG_CNT_HIGH_BLOCK_NUM_SHIFT;
	val = HISNFC100_ADDRH_SET(block_num_h);
	hisfc_write(host, HISNFC100_ADDRH, val);

	page_num = host->addr_value[1] - (block_num << pages_per_block_shift);
	val = ((block_num & REG_CNT_BLOCK_NUM_MASK) << REG_CNT_BLOCK_NUM_SHIFT)
	     | ((page_num & REG_CNT_PAGE_NUM_MASK) << REG_CNT_PAGE_NUM_SHIFT)
	     | (addr_of & REG_CNT_ECC_OFFSET_MASK);
	hisfc_write(host, HISNFC100_ADDRL, val);
}

/*****************************************************************************/
static void hisnfc100_send_cmd_pageprog(struct hisnfc_host *host)
{
	unsigned val;
	struct hisnfc_op *spi = host->spi;

	host->op_fail = 1;

	val = spi->driver->wait_ready(spi);
	if (val) {
		printf("%s: dma page program wait ready fail! status[%#x]\n",
			__func__, val);
		return;
	}

	if (spi->driver->write_enable(spi)) {
		printf("%s dma page program write enable failed!\n", __func__);
		return;
	}

	host->set_system_clock(spi->write, ENABLE);

	hisfc_write(host, HISNFC100_INT_CLR, HISNFC100_INT_CLR_ALL);

	val = HISNFC100_OP_CFG_MEM_IF_TYPE(spi->write->iftype);
	hisfc_write(host, HISNFC100_OP_CFG, val);

	hisnfc100_set_page_addr(host, 0);

	hisfc_write(host, HISNFC100_DMA_CTRL, HISNFC100_DMA_CTRL_ALL_ENABLE);
	hisfc_write(host, HISNFC100_DMA_SADDR_D, host->dma_buffer);
	hisfc_write(host, HISNFC100_DMA_SADDR_OOB, host->dma_oob);

	hisnfc100_dma_sync(host, 1);

	val = HISNFC100_OP_CTRL_WR_OPCODE(spi->write->cmd)
		| HISNFC100_OP_CTRL_CS_OP(host->cmd_option.chipselect)
		| HISNFC100_OP_CTRL_OP_TYPE(OP_TYPE_DMA)
		| HISNFC100_OP_CTRL_RW_OP(RW_OP_WRITE)
		| HISNFC100_OP_CTRL_OP_READY;
	hisfc_write(host, HISNFC100_OP_CTRL, val);

	HISNFC100_DMA_WAIT_INT_FINISH(host);

	host->op_fail = 0;

	if (DEBUG_WRITE) {
		val = spi->driver->wait_ready(spi);
		if (val & STATUS_P_FAIL_MASK)
			printf("hisnfc100: dma page program failed! status[%#x]\n",
			       val);
	}
}

/*****************************************************************************/
static void hisnfc100_send_cmd_readstart(struct hisnfc_host *host)
{
	unsigned val, addr_of = 0, ecc_step;
	struct hisnfc_op *spi = host->spi;
	struct mtd_info *mtd = nand_to_mtd(host->chip);

	val = spi->driver->wait_ready(spi);
	if (val) {
		printf("%s: dma read wait ready fail! status[%#x]\n", __func__,
		       val);
		mtd->ecc_stats.failed++;
		return;
	}

	host->set_system_clock(spi->read, ENABLE);

	hisfc_write(host, HISNFC100_INT_CLR, HISNFC100_INT_CLR_ALL);

	if (host->cmd_option.last_cmd == NAND_CMD_READOOB) {
		host->cmd_option.op_config =
				HISNFC100_OP_CFG_RD_OP_SEL(RD_OP_READ_OOB);
		switch (host->ecctype) {
		case NAND_ECC_8BIT:
			addr_of = REG_CNT_ECC_8BIT_OFFSET;
			break;
		case NAND_ECC_16BIT:
			addr_of = REG_CNT_ECC_16BIT_OFFSET;
			break;
		case NAND_ECC_24BIT:
			addr_of = REG_CNT_ECC_24BIT_OFFSET;
			break;
		case NAND_ECC_0BIT:
		default:
			break;
		}
	} else {
		host->cmd_option.op_config =
				HISNFC100_OP_CFG_RD_OP_SEL(RD_OP_READ_PAGE);
	}

	val = host->cmd_option.op_config
		| HISNFC100_OP_CFG_MEM_IF_TYPE(spi->read->iftype)
		| HISNFC100_OP_CFG_DUMMY_ADDR_NUM(spi->read->dummy);
	hisfc_write(host, HISNFC100_OP_CFG, val);

	hisnfc100_set_page_addr(host, addr_of);

	hisfc_write(host, HISNFC100_DMA_CTRL, HISNFC100_DMA_CTRL_ALL_ENABLE);
	hisfc_write(host, HISNFC100_DMA_SADDR_D, host->dma_buffer);
	hisfc_write(host, HISNFC100_DMA_SADDR_OOB, host->dma_oob);

	hisnfc100_dma_sync(host, 0);

	val = HISNFC100_OP_CTRL_RD_OPCODE(spi->read->cmd)
		| HISNFC100_OP_CTRL_CS_OP(host->cmd_option.chipselect)
		| HISNFC100_OP_CTRL_OP_TYPE(OP_TYPE_DMA)
		| HISNFC100_OP_CTRL_RW_OP(RW_OP_READ)
		| HISNFC100_OP_CTRL_OP_READY;
	hisfc_write(host, HISNFC100_OP_CTRL, val);

	HISNFC100_DMA_WAIT_INT_FINISH(host);

	hisnfc100_dma_sync(host, 0);

	if (host->cmd_option.last_cmd == NAND_CMD_READOOB)
		return;

	val = hisfc_read(host, HISNFC100_ECC_ERR_NUM);
	for (ecc_step = host->pagesize >> 10; ecc_step; ecc_step--) {
		unsigned char err_num = GET_ECC_ERR_NUM(ecc_step - 1, val);

		if (err_num == 0xff)
			mtd->ecc_stats.failed++;
		else
			mtd->ecc_stats.corrected += err_num;
	}
}

/*****************************************************************************/
static void hisnfc100_send_cmd_erase(struct hisnfc_host *host)
{
	unsigned val;
	struct hisnfc_op *spi = host->spi;

	host->op_fail = 1;

	val = spi->driver->wait_ready(spi);
	if (val) {
		printf("hisnfc: erase wait ready fail! status[%#x]\n", val);
		return;
	}

	if (spi->driver->write_enable(spi)) {
		printf("%s erase write enable failed!\n", __func__);
		return;
	}

	host->set_system_clock(spi->erase, ENABLE);

	hisfc_write(host, HISNFC100_INT_CLR, HISNFC100_INT_CLR_ALL);

	hisfc_write(host, HISNFC100_OPCODE, spi->erase->cmd);

	val = HISNFC100_OP_ADDRH_BLOCK_MASK(host->addr_value[1])
		| HISNFC100_OP_ADDRL_BLOCK_MASK(host->addr_value[0]);
	hisfc_write(host, HISNFC100_OP_ADDR, val);

	hisfc_write(host, HISNFC100_OP_CFG, HISNFC100_OP_CFG_DIR_TRANS_ENABLE);

	val = HISNFC100_OP_SEL_CS(host->cmd_option.chipselect)
		| HISNFC100_OP_ADDR_NUM(STD_OP_ADDR_NUM)
		| HISNFC100_OP_OPCODE_EN(ENABLE)
		| HISNFC100_OP_ADDR_EN(ENABLE)
		| HISNFC100_OP_START;
	hisfc_write(host, HISNFC100_OP, val);

	HISNFC100_CMD_WAIT_CPU_FINISH(host);

	host->op_fail = 0;

	if (DEBUG_ERASE) {
		val = spi->driver->wait_ready(spi);
		if (val & STATUS_E_FAIL_MASK)
			printf("hisnfc100: erase failed! status[%#x]\n", val);
	}
}

/*****************************************************************************/
static void hisnfc100_send_cmd_status(struct hisnfc_host *host)
{
	unsigned regval, addr = 0;

	if ((host->cmd_option.last_cmd == NAND_CMD_ERASE1)
	    || (host->cmd_option.last_cmd == NAND_CMD_PAGEPROG))
		addr = PROTECTION_ADDR;
	else
		addr = STATUS_ADDR;

	spi_feature_op(host, GET_OP, addr, &regval);
}

/*****************************************************************************/
static void hisnfc100_send_cmd_readid(struct hisnfc_host *host)
{
	hisfc_write(host, HISNFC100_INT_CLR, HISNFC100_INT_CLR_OP_DONE);
	hisfc_write(host, HISNFC100_OPCODE, SPI_CMD_RDID);
	hisfc_write(host, HISNFC100_OP_ADDR, READ_ID_ADDR);
	hisfc_write(host, HISNFC100_DATA_NUM,
			HISNFC100_DATA_NUM_CNT(MAX_ID_LEN));
	hisfc_write(host, HISNFC100_OP_CFG, HISNFC100_OP_CFG_DIR_TRANS_ENABLE);

	hisfc_write(host, HISNFC100_OP,
			HISNFC100_OP_SEL_CS(host->cmd_option.chipselect)
			| HISNFC100_OP_ADDR_NUM(READ_ID_ADDR_NUM)
			| HISNFC100_OP_OPCODE_EN(ENABLE)
			| HISNFC100_OP_ADDR_EN(ENABLE)
			| HISNFC100_OP_DATE_READ_EN(ENABLE)
			| HISNFC100_OP_START);

	HISNFC100_CMD_WAIT_CPU_FINISH(host);
}

/*****************************************************************************/
static void hisnfc100_send_cmd_reset(struct hisnfc_host *host)
{
	hisfc_write(host, HISNFC100_INT_CLR, HISNFC100_INT_CLR_OP_DONE);
	hisfc_write(host, HISNFC100_OPCODE, SPI_CMD_RESET);
	hisfc_write(host, HISNFC100_OP_CFG, HISNFC100_OP_CFG_DIR_TRANS_ENABLE);
	hisfc_write(host, HISNFC100_OP,
			HISNFC100_OP_SEL_CS(host->cmd_option.chipselect)
			| HISNFC100_OP_OPCODE_EN(ENABLE)
			| HISNFC100_OP_START);

	HISNFC100_CMD_WAIT_CPU_FINISH(host);
}

/*****************************************************************************/
static uint8_t hisnfc100_read_byte(struct mtd_info *mtd)
{
	unsigned char value = 0, wp;
	struct nand_chip *chip = mtd_to_nand(mtd);
	struct hisnfc_host *host = chip->priv;

	if (host->cmd_option.command == NAND_CMD_READID) {
		if (host->offset >= READ_ID_LEN)
			return 0;
		return readb(chip->IO_ADDR_R + host->offset++);
	}

	if (host->cmd_option.command == NAND_CMD_STATUS) {
		value = hisfc_read(host, HISNFC100_STATUS);
		if ((host->cmd_option.last_cmd == NAND_CMD_ERASE1)
		    || (host->cmd_option.last_cmd == NAND_CMD_PAGEPROG)) {
			host->cmd_option.last_cmd = 0;
			return NAND_STATUS_READY |
			       (ANY_BP_ENABLE(value) ? 0 : NAND_STATUS_WP);
		}

		wp = host->protected ? 0 : NAND_STATUS_WP;

		if (value & STATUS_OIP_MASK)
			return wp;

		if ((chip->state == FL_ERASING || chip->state == FL_WRITING)
		    && host->op_fail)
			return wp | NAND_STATUS_READY | NAND_STATUS_FAIL;

		if ((chip->state == FL_ERASING) && (value & STATUS_E_FAIL_MASK))
			return wp | NAND_STATUS_READY | NAND_STATUS_FAIL;

		if ((chip->state == FL_WRITING) && (value & STATUS_P_FAIL_MASK))
			return wp | NAND_STATUS_READY | NAND_STATUS_FAIL;

		return wp | NAND_STATUS_READY;
	}

	if (host->cmd_option.last_cmd == NAND_CMD_READOOB)
		return readb(host->dma_oob + host->column + host->offset++);

	return readb(host->buffer + host->column + host->offset++);
}

/*****************************************************************************/
static u16 hisnfc100_read_word(struct mtd_info *mtd)
{
	struct nand_chip *chip = mtd_to_nand(mtd);
	struct hisnfc_host *host = chip->priv;

	host->offset += 2;
	return readw(host->buffer + host->column + host->offset - 2);
}

/*****************************************************************************/
static void hisnfc100_write_buf(struct mtd_info *mtd,
	const uint8_t *buf, int len)
{
	struct nand_chip *chip = mtd_to_nand(mtd);
	struct hisnfc_host *host = chip->priv;

	memcpy(host->buffer + host->column + host->offset, buf, len);
	host->offset += len;
}

/*****************************************************************************/
static void hisnfc100_read_buf(struct mtd_info *mtd, uint8_t *buf, int len)
{
	struct nand_chip *chip = mtd_to_nand(mtd);
	struct hisnfc_host *host = chip->priv;
	char *base = host->buffer;

	if (host->cmd_option.last_cmd == NAND_CMD_READOOB)
		base += host->pagesize;

	memcpy(buf, base + host->column + host->offset, len);
	host->offset += len;
}

/*****************************************************************************/
static void hisnfc100_select_chip(struct mtd_info *mtd, int chipselect)
{
	struct nand_chip *chip = mtd_to_nand(mtd);
	struct hisnfc_host *host = chip->priv;

	if (chipselect < 0)
		return;

	if (chipselect > CONFIG_HISNFC100_MAX_CHIP)
		DBG_BUG("invalid chipselect: %d\n", chipselect);

	host->cmd_option.chipselect = chipselect + 1;

	switch (chip->state) {
	case FL_ERASING:
		host->cmd_option.last_cmd = NAND_CMD_ERASE1;
		break;

	case FL_WRITING:
		host->cmd_option.last_cmd = NAND_CMD_PAGEPROG;
		break;

	default:
		break;
	}
}

/*****************************************************************************/
static void hisnfc100_cmdfunc(struct mtd_info *mtd, unsigned int command,
			      int column, int page_addr)
{
	struct nand_chip *chip = mtd_to_nand(mtd);
	struct hisnfc_host *host = chip->priv;

	host->cmd_option.command = command;

	switch (command) {
	case NAND_CMD_RESET:
		host->send_cmd_reset(host);
		chip->dev_ready(mtd);
		break;

	case NAND_CMD_READID:
		memset((unsigned char *)(chip->IO_ADDR_R), 0, READ_ID_LEN);
		host->offset = 0;
		host->cmd_option.last_cmd = command;
		host->cmd_option.date_num = MAX_ID_LEN;
		host->send_cmd_readid(host);
		break;

	case NAND_CMD_STATUS:
		host->send_cmd_status(host);
		break;

	case NAND_CMD_READOOB:
	case NAND_CMD_READ0:
		host->cmd_option.last_cmd = command;
		host->offset = 0;
		host->column = column < 0 ? 0 : column;
		host->addr_value[1] = page_addr;
		host->send_cmd_readstart(host);
		break;

	case NAND_CMD_SEQIN:
		memset(host->buffer, 0xff, host->pagesize + host->oobsize);
		host->offset = 0;
		host->column = column < 0 ? 0 : column;
		host->addr_value[1] = page_addr;
		break;

	case NAND_CMD_PAGEPROG:
		host->send_cmd_pageprog(host);
		break;

	case NAND_CMD_ERASE1:
		host->cmd_option.last_cmd = NAND_CMD_ERASE2;
		host->addr_value[0] = page_addr;
		host->addr_value[1] = (unsigned int)page_addr >> 16;
		host->send_cmd_erase(host);
		break;

	case NAND_CMD_ERASE2:
	case NAND_CMD_READSTART:
		break;

	default:
		printf("%s not support command 0x%08x:\n", mtd->name, command);
		break;
	}
}

/*****************************************************************************/
static int hisnfc100_dev_ready(struct mtd_info *mtd)
{
	unsigned regval;
	unsigned deadline = 0;
	struct nand_chip *chip = mtd_to_nand(mtd);
	struct hisnfc_host *host = chip->priv;

	do {
		spi_feature_op(host, GET_OP, STATUS_ADDR, &regval);
		if (!(regval & STATUS_OIP_MASK))
			return 1;
		udelay(1);
	} while (deadline++ < (40 << 20));

	printf("Wait spi nand flash ready timeout.\n");

	return 0;
}

/*****************************************************************************/
static struct nand_ecclayout nand_ecc_default = {
	.oobfree = {{2, 30} }
};

/*****************************************************************************/
static struct nand_config_info hisnfc_spi_nand_config_table[] = {
	{NAND_PAGE_4K,	NAND_ECC_24BIT,	200,		&nand_ecc_default},
	{NAND_PAGE_4K,	NAND_ECC_16BIT,	144,		&nand_ecc_default},
	{NAND_PAGE_4K,	NAND_ECC_8BIT,	128/*88*/,	&nand_ecc_default},
	{NAND_PAGE_4K,	NAND_ECC_0BIT,	32,		&nand_ecc_default},

	{NAND_PAGE_2K,	NAND_ECC_24BIT,	128/*116*/,	&nand_ecc_default},
	{NAND_PAGE_2K,	NAND_ECC_16BIT,	88,		&nand_ecc_default},
	{NAND_PAGE_2K,	NAND_ECC_8BIT,	64/*60*/,	&nand_ecc_default},
	{NAND_PAGE_2K,	NAND_ECC_0BIT,	32,		&nand_ecc_default},

	{0, 0, 0, NULL},
};

/*****************************************************************************/
static struct nand_config_info *hisnfc100_force_ecc(struct mtd_info *mtd,
		int pagetype, int ecctype, char *cfgmsg, int allow_pagediv)
{
	int pagesize;
	struct nand_config_info *fit = NULL;
	struct nand_config_info *info = hisnfc_spi_nand_config_table;

	for (; info->layout; info++) {
		if (info->pagetype == pagetype && info->ecctype == ecctype) {
			fit = info;
			break;
		}
	}

	if (!fit) {
		nand_register_dump();
		DBG_BUG(ERSTR_DRIVER "Driver(%s mode) does not support this" \
			" Nand Flash pagesize:%s, ecctype:%s\n", cfgmsg,
			nand_page_name(pagetype), nand_ecc_name(ecctype));
		return NULL;
	}

	pagesize = nandpage_type2size(pagetype);
	if ((pagesize != mtd->writesize)
		&& (pagesize > mtd->writesize || !allow_pagediv)) {
		nand_register_dump();
		DBG_BUG(ERSTR_HARDWARE "Hardware (%s mode) configure pagesize" \
			" %d, but the Nand Flash pageszie is %d\n", cfgmsg,
			pagesize, mtd->writesize);
		return NULL;
	}

	if (fit->oobsize > mtd->oobsize) {
		DBG_BUG(ERSTR_HARDWARE "(%s mode) The Nand Flash offer space" \
			" area is %d bytes, but the controller request %d" \
			"bytes in ecc %s. Please make sure the hardware ECC " \
			"configuration is correct.", cfgmsg, mtd->oobsize,
			fit->oobsize, nand_ecc_name(ecctype));
		return NULL;
	}

	return fit;
}

/*****************************************************************************/
int hisnfc100_ecc_probe(struct mtd_info *mtd)
{
	struct nand_chip *chip = mtd_to_nand(mtd);
	struct nand_config_info *best = NULL;
	struct hisnfc_host *host = chip->priv;
	unsigned reg_pagetype, reg_ecctype, pagetype, ecctype;

	reg_pagetype = (host->NFC_CFG & PAGE_SIZE_MASK) >> PAGE_SIZE_SHIFT;
	switch (reg_pagetype) {
	case 0:
		pagetype = NAND_PAGE_2K;
		break;
	case 1:
		pagetype = NAND_PAGE_4K;
		break;
	default:
		pagetype = NAND_PAGE_2K;
	}

	reg_ecctype = (host->NFC_CFG & ECC_TYPE_MASK) >> ECC_TYPE_SHIFT;
	switch (reg_ecctype) {
	case 0x01:
		ecctype = NAND_ECC_8BIT;
		break;
	case 0x02:
		ecctype = NAND_ECC_16BIT;
		break;
	case 0x03:
		ecctype = NAND_ECC_24BIT;
		break;
	case 0:
	default:
		ecctype = NAND_ECC_8BIT;
	}
	best = hisnfc100_force_ecc(mtd, pagetype, ecctype,
			"hardware config", 0);

	if (!best)
		DBG_BUG(ERSTR_HARDWARE
			"Please configure SPI Nand Flash pagesize and ecctype!\n");

	if (best->ecctype != NAND_ECC_0BIT)
		mtd->oobsize = best->oobsize;

	chip->ecc.layout = best->layout;
	chip->bits_per_cell = 1;

	host->ecctype  = best->ecctype;
	host->pagesize = nandpage_type2size(best->pagetype);
	host->oobsize  = mtd->oobsize;
	host->block_page_mask = ((mtd->erasesize / mtd->writesize) - 1);

	host->dma_oob = host->dma_buffer + host->pagesize;

	mtd->ecc_strength = host->ecctype;

	if (mtd->writesize > SPI_NAND_MAX_PAGESIZE
		|| mtd->oobsize > SPI_NAND_MAX_OOBSIZE) {
		DBG_BUG(ERSTR_DRIVER "Driver does not support this Nand " \
			"Flash. Please increase SPI_NAND_MAX_PAGESIZE and " \
			"SPI_NAND_MAX_OOBSIZE.\n");
	}

	printf("SPI Nand: page %s, ecc %s (hardware config)\n",
	       nand_page_name(best->pagetype), nand_ecc_name(best->ecctype));

	return 0;
}

/*****************************************************************************/
static void hisnfc100_nand_init(struct nand_chip *chip)
{
	memset((char *)chip->IO_ADDR_R, 0xff, HISNFC100_BUFFER_LEN);

	chip->read_byte   = hisnfc100_read_byte;
	chip->read_word   = hisnfc100_read_word;
	chip->write_buf   = hisnfc100_write_buf;
	chip->read_buf    = hisnfc100_read_buf;

	chip->select_chip = hisnfc100_select_chip;

	chip->cmdfunc     = hisnfc100_cmdfunc;
	chip->dev_ready   = hisnfc100_dev_ready;

	chip->chip_delay  = HISNFC100_CHIP_DELAY;

	chip->options     = NAND_BBT_SCANNED;

	chip->ecc.layout  = NULL;
	chip->ecc.mode    = NAND_ECC_NONE;
}

/*****************************************************************************/
static int hisnfc100_host_init(struct hisnfc_host *host)
{
	unsigned regval;

	host->iobase  = (void __iomem *)CONFIG_HISNFC100_BUFFER_BASE_ADDRESS;
	host->regbase = (void __iomem *)CONFIG_HISNFC100_REG_BASE_ADDRESS;

	host->set_system_clock   = hisnfc100_set_system_clock;

	host->set_system_clock(NULL, ENABLE);

	regval = hisfc_read(host, HISNFC100_CFG);
	if (((regval & DEVICE_TYPE_MASK) >> DEVICE_TYPE_SHIFT)
		!= DEVICE_TYPE_NAND_FLASH) {
		printf("%s: Device type(SPI nor flash) error.\n", __func__);
		return -ENXIO;
	}

	if ((regval & OP_MODE_MASK) == OP_MODE_BOOT)
		regval |= HISNFC100_CFG_OP_MODE(OP_MODE_NORMAL);

	hisfc_write(host, HISNFC100_CFG, regval);

	host->NFC_CFG = regval;

	host->addr_value[0] = 0;
	host->addr_value[1] = 0;

	host->buffer = memalign(ARCH_DMA_MINALIGN,
				ALIGN(HISNFC100_BUFFER_LEN, ARCH_DMA_MINALIGN));
	if (!host->buffer) {
		printf("hisnfc100: Can't malloc memory for NAND driver.\n");
		return -ENOMEM;
	}
	memset(host->buffer, 0xff, HISNFC100_BUFFER_LEN);

	host->dma_buffer = (unsigned int)host->buffer;

	host->send_cmd_pageprog  = hisnfc100_send_cmd_pageprog;
	host->send_cmd_status    = hisnfc100_send_cmd_status;
	host->send_cmd_readstart = hisnfc100_send_cmd_readstart;
	host->send_cmd_erase     = hisnfc100_send_cmd_erase;
	host->send_cmd_readid    = hisnfc100_send_cmd_readid;
	host->send_cmd_reset     = hisnfc100_send_cmd_reset;

	hisfc_write(host, HISNFC100_TIMING_CFG,
			HISNFC100_TIMING_CFG_TCSH(CS_HOLD_TIME)
			| HISNFC100_TIMING_CFG_TCSS(CS_SETUP_TIME)
			| HISNFC100_TIMING_CFG_TSHSL(CS_DESELECT_TIME));
	return 0;
}

/*****************************************************************************/
static int hisnfc100_version_check(void)
{
	unsigned regval;

	regval = readl(CONFIG_HISNFC100_REG_BASE_ADDRESS + HISNFC100_VERSION);

	return (HISNFC_VER_100 != regval);
}

/*****************************************************************************/
int board_nand_init(struct nand_chip *nand)
{
	struct hisnfc_host *host = &snfc_host;

	if (host->chip)
		return 0;

	printf("Check SPI Nand Flash Controller v100 ... ");
	if (hisnfc100_version_check()) {
		printf("\n");
		return -ENODEV;
	}
	printf("Found\n");

	memset((char *)host, 0, sizeof(struct hisnfc_host));

	host->chip = nand;
	if (hisnfc100_host_init(host)) {
		printf("hisnfc100: failed to allocate device buffer.\n");
		host->chip = 0;
		return -ENOMEM;
	}

	nand->priv = host;
	hisnfc100_nand_init(nand);

	spi_nand_ids_register();
	nand_oob_resize = hisnfc100_ecc_probe;

	return 0;
}

/*****************************************************************************/
int nand_get_ecctype(void)
{
	if (!snfc_host.chip) {
		printf("spi nand flash uninitialized.\n");
		return -1;
	}

	return match_ecc_type_to_yaffs(snfc_host.ecctype);
}

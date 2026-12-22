/*
 * Copyright (c) HiSilicon (Shanghai) Technologies Co., Ltd. 2020-2023. All rights reserved.
 */

#include "fmc100.h"
#include <common.h>
#include <malloc.h>
#include <asm/io.h>
#include <asm/cache.h>
#include <errno.h>
#include <asm/arch/platform.h>
#include <linux/mtd/mtd.h>
#include <openipc-spinor.h>

int write_bp_area_check(struct fmc_host* const host, u_int to, size_t len)
{
#ifdef CONFIG_SPI_BLOCK_PROTECT
	if (host->level) {
		if ((host->cmp == BP_CMP_TOP) && ((to + len) > host->start_addr)) {
			puts("\n");
			db_msg("Reg write area[%#x => %zd] was locked\n",
					host->start_addr, (to + len));
			return -EINVAL;
		}

		if ((host->cmp == BP_CMP_BOTTOM) && (to < host->end_addr)) {
			unsigned end = ((to + len) > host->end_addr) ?
				host->end_addr : (to + len);

			puts("\n");
			db_msg("Reg write area[%#x => %#x] was locked\n", to,
					end);
			return -EINVAL;
		}
	}
#endif
	return 0;
}

static void fmc100_dma_transfer(struct fmc_spi* const spi,
			 unsigned int spi_start_addr, unsigned char* const dma_buffer,
			 unsigned char rw_op, unsigned int size)
{
	unsigned char if_type = 0;
	unsigned char dummy = 0;
	unsigned char w_cmd = 0;
	unsigned char r_cmd = 0;
	unsigned int regval;
	struct fmc_host *host = spi->host;

	fmc_pr(DMA_DB, "\t\t *-Start dma transfer => [%#x], len[%#x], buf = %p\n",
	       spi_start_addr, size, dma_buffer);

	regval = FMC_INT_CLR_ALL;
	fmc_write(host, FMC_INT_CLR, regval);
	fmc_pr(DMA_DB, "\t\t   Set INT_CLR[%#x]%#x\n", FMC_INT_CLR, regval);

	regval = spi_start_addr;
	fmc_write(host, FMC_ADDRL, regval);
	fmc_pr(DMA_DB, "\t\t   Set ADDRL[%#x]%#x\n", FMC_ADDRL, regval);

	if (rw_op == RW_OP_WRITE) {
		if_type = spi->write->iftype;
		dummy = spi->write->dummy;
		w_cmd = spi->write->cmd;
	} else if (rw_op == RW_OP_READ) {
		if_type = spi->read->iftype;
		dummy = spi->read->dummy;
		r_cmd = spi->read->cmd;
	}

#if !defined(CONFIG_TARGET_HI3516CV200_FAMILY) && \
	!defined(CONFIG_TARGET_HI3516CV300_FAMILY) && \
	!defined(CONFIG_TARGET_HI3519V101_FAMILY)
	regval = op_cfg_fm_cs(spi->chipselect) | OP_CFG_OEN_EN |
		 op_cfg_mem_if_type(if_type) | op_cfg_addr_num(spi->addrcycle) |
		 op_cfg_dummy_num(dummy);
#else
	regval = op_cfg_fm_cs(spi->chipselect) |
		 op_cfg_mem_if_type(if_type) | op_cfg_addr_num(spi->addrcycle) |
		 op_cfg_dummy_num(dummy);
#endif
	fmc_write(host, FMC_OP_CFG, regval);
	fmc_pr(DMA_DB, "\t\t   Set OP_CFG[%#x]%#x\n", FMC_OP_CFG, regval);

	regval = fmc_dma_len_set(size);
	fmc_write(host, FMC_DMA_LEN, regval);
	fmc_pr(DMA_DB, "\t\t   Set DMA_LEN[%#x]%#x\n", FMC_DMA_LEN, regval);
#ifdef CONFIG_ARM64
	/* get hight 32 bits */
	regval = (((uintptr_t)dma_buffer & FMC_DMA_SADDRH_MASK) >> 32);
	fmc_write(host, FMC_DMA_SADDRH_D0, regval);
	fmc_pr(DMA_DB, "\t\t   Set DMA_SADDRH_D0[%#x]%#x\n", FMC_DMA_SADDRH_D0,
	       regval);
#endif

	regval = (unsigned int)((uintptr_t)dma_buffer);
	fmc_write(host, FMC_DMA_SADDR_D0, regval);
	fmc_pr(DMA_DB, "\t\t   Set DMA_SADDR_D0[%#x]%#x\n", FMC_DMA_SADDR_D0,
	       regval);

	regval = op_ctrl_rd_opcode(r_cmd) | op_ctrl_wr_opcode(w_cmd) |
		 op_ctrl_rw_op(rw_op) | OP_CTRL_DMA_OP_READY;

	fmc_write(host, FMC_OP_CTRL, regval);
	fmc_pr(DMA_DB, "\t\t   Set OP_CTRL[%#x]%#x\n", FMC_OP_CTRL, regval);

	fmc_dma_wait_int_finish(host);

	fmc_pr(DMA_DB, "\t\t *-End dma transfer.\n");
}

#ifdef FMC100_SPI_NOR_SUPPORT_REG_READ
static char *fmc100_reg_read_buf(struct fmc_host *host,
				struct fmc_spi *spi,
				unsigned int spi_start_addr,
				unsigned int size,
				unsigned char *buffer)
{
	unsigned int regval;

	fmc_pr(DMA_DB, "* Start reg read, from:%#x len:%#x\n", spi_start_addr,
	       size);

	if (size > FMC100_REG_RD_MAX_SIZE)
		db_bug("reg read out of reg range.\n");

	fmc_write(host, FMC_ADDRL, spi_start_addr);
	fmc_pr(DMA_DB, "  Set ADDRL[%#x]%#x\n", FMC_ADDRL, spi_start_addr);

	regval = fmc_data_num_cnt(size);
	fmc_write(host, FMC_DATA_NUM, regval);
	fmc_pr(DMA_DB, "  Set DATA_NUM[%#x]%#x\n", FMC_DATA_NUM, regval);

	regval = op_ctrl_rd_opcode(spi->read->cmd) |
		 op_ctrl_dma_op(OP_TYPE_REG) |
		 op_ctrl_rw_op(RW_OP_READ) |
		 OP_CTRL_DMA_OP_READY;
	fmc_write(host, FMC_OP_CTRL, regval);
	fmc_pr(DMA_DB, "  Set OP_CTRL[%#x]%#x\n", FMC_OP_CTRL, regval);

	fmc_cmd_wait_cpu_finish(host);
	if (!host->iobase)
		return NULL;
	if (memcpy_s(buffer, size, host->iobase, size))
		return NULL;

	fmc_pr(DMA_DB, "*-End reg page read.\n");

	return (char*)buffer;
}

static int read_to_buff(struct fmc_host *host,
			struct fmc_spi *spi,
			loff_t from,
			size_t len,
			char *buf)
{
	int num;
	int chip_idx = 0;
	unsigned char *ptr = (u_char *)buf;
	int ret = 0;

	while (len > 0) {
		while (from >= spi->chipsize) {
			from -= spi->chipsize;
			chip_idx++;
			spi++;
			if ((chip_idx == CONFIG_SPI_NOR_MAX_CHIP_NUM) || (!spi->name)) {
				db_bug("read memory out of range.\n");
				ret = -1;
				return ret;
			}
			if (spi->driver->wait_ready(spi)) {
				ret = -1;
				return ret;
			}
			host->set_system_clock(spi->read, ENABLE);
		}

		num = ((from + len) >= spi->chipsize) ? (spi->chipsize - from) : len;

		while (num >= FMC100_REG_RD_MAX_SIZE) {
			fmc100_reg_read_buf(host, spi,
					      from, FMC100_REG_RD_MAX_SIZE, ptr);
			ptr += FMC100_REG_RD_MAX_SIZE;
			from += FMC100_REG_RD_MAX_SIZE;
			len -= FMC100_REG_RD_MAX_SIZE;
			num -= FMC100_REG_RD_MAX_SIZE;
		}

		if (num) {
			fmc100_reg_read_buf(host, spi, from, num, ptr);
			from += num;
			ptr += num;
			len -= num;
		}
	}
	return ret;
}

static ssize_t  fmc100_reg_read(struct spi_flash *spiflash, loff_t from,
				size_t len, char *buf)
{
	int result = -EIO;
	struct fmc_host *host = spiflash_to_host(spiflash);
	struct fmc_spi *spi = host->spi;
	unsigned char *fmc_ip;
	int ret;

	if (((from + len) > spiflash->size) || (!len)) {
		db_msg("read area out of range or len is zero\n");
		return -EINVAL;
	}

	fmc_ip = get_fmc_ip();
	if (*fmc_ip) {
		printf("Warning: FMC IP is busy, Please try again.\n");
		udelay(100); /* delay 100 us */
		return -EBUSY;
	} else {
		fmc_dev_type_switch(FLASH_TYPE_SPI_NOR);
		(*fmc_ip)++;
	}

	if (spi->driver->wait_ready(spi)) {
		db_msg("Error: Dma read wait ready fail!\n");
		result = -EBUSY;
		goto fail;
	}

	host->set_system_clock(spi->read, ENABLE);

	ret = read_to_buff(host, spi, from, len, buf);
	if (ret)
		goto fail;

	result = 0;

fail:
	(*fmc_ip)--;
	return result;
}
#endif
static int dma_cycle_op(struct spi_flash *spiflash, unsigned char rw_op,
				loff_t from, loff_t len, const void *buf)
{
	int op_len;
	loff_t num;
	int chip_idx = 0;
	struct spi_op *op = NULL;
	struct fmc_host *host = spiflash_to_host(spiflash);
	struct fmc_spi *spi = host->spi;

	if (rw_op == RW_OP_READ) {
		op_len = FMC100_DMA_RD_MAX_SIZE;
		op = spi->read;
	} else {
		op_len = FMC100_DMA_WR_MAX_SIZE;
		op = spi->write;
	}

	while (len) {
		num = ((len >= op_len) ? op_len : len);

		while (from >= spi->chipsize) {
			from -= spi->chipsize;
			chip_idx++;
			spi++;
			if ((chip_idx == CONFIG_SPI_NOR_MAX_CHIP_NUM) || (!spi->name)) {
				db_bug("read memory out of range.\n");
				return -1;
			}

			if (spi->driver->wait_ready(spi)) {
				db_msg("Error: Dma op wait ready fail!!\n");
				return -EBUSY;
			}

			host->set_system_clock(op, ENABLE);
		}

		if (from + num > spi->chipsize)
			num = spi->chipsize - from;

		fmc100_dma_transfer(spi, from, (u_char *)buf,
				rw_op, num);
		from += num;
		buf  += num;
		len  -= num;
	}
	return 0;
}

#ifndef FMC100_SPI_NOR_SUPPORT_REG_READ
static ssize_t  fmc100_dma_read(struct spi_flash* const spiflash, loff_t from, size_t len,
				unsigned char* const buf)
{
	int result = -EIO;
	struct fmc_host *host = spiflash_to_host(spiflash);
	struct fmc_spi *spi = host->spi;
	unsigned char *fmc_ip = NULL;

	fmc_pr(RD_DBG, "\t|*-Start dma read, from:%#llx len:%#lx\n", from, (long)len);

	if (((from + len) > spiflash->size) || (!len)) {
		db_msg("read area out of range[%#x].\n", spiflash->size);
		return -EINVAL;
	}

	fmc_ip = get_fmc_ip();
	if (*fmc_ip) {
		printf("Warning: FMC IP is busy, Please try again.\n");
		udelay(100); /* delay 100 us */
		return -EBUSY;
	} else {
		fmc_dev_type_switch(FLASH_TYPE_SPI_NOR);
		(*fmc_ip)++;
	}

	if (spi->driver->wait_ready(spi)) {
		db_msg("Error: Dma read wait ready fail!\n");
		result = -EBUSY;
		goto fail;
	}

	host->set_system_clock(spi->read, ENABLE);

#ifndef CONFIG_SYS_DCACHE_OFF
	invalidate_dcache_range((uintptr_t)buf & ~(ARCH_DMA_MINALIGN - 1),
				ALIGN((uintptr_t)(buf + len), ARCH_DMA_MINALIGN));
#endif
	if (dma_cycle_op(spiflash, RW_OP_READ, from, len, buf))
		goto fail;

#ifndef CONFIG_SYS_DCACHE_OFF
	invalidate_dcache_range((uintptr_t)buf & ~(ARCH_DMA_MINALIGN - 1),
				ALIGN((uintptr_t)(buf + len), ARCH_DMA_MINALIGN));
#endif

	result = 0;
fail:
	(*fmc_ip)--;

	fmc_pr(RD_DBG, "\t|*-End dma read.\n");

	return result;
}
#endif

void fmc100_read_ids(const struct fmc_spi *spi, u_char cs, u_char* const id)
{
	unsigned int reg;
	struct fmc_host *host = NULL;

	if (!spi || !spi->host || !id)
		return;
	host = spi->host;
	if (!host->iobase)
		return;
	fmc_pr(BT_DBG, "\t|||*-Start Read SPI(cs:%d) ID.\n", cs);

	reg = fmc_cmd_cmd1(SPI_CMD_RDID);
	fmc_write(host, FMC_CMD, reg);
	fmc_pr(BT_DBG, "\t||||-Set CMD[%#x]%#x\n", FMC_CMD, reg);

	reg = op_cfg_fm_cs(cs) | OP_CFG_OEN_EN;
	fmc_write(host, FMC_OP_CFG, reg);
	fmc_pr(BT_DBG, "\t||||-Set OP_CFG[%#x]%#x\n", FMC_OP_CFG, reg);

	reg = fmc_data_num_cnt(MAX_SPI_NOR_ID_LEN);
	fmc_write(host, FMC_DATA_NUM, reg);
	fmc_pr(BT_DBG, "\t||||-Set DATA_NUM[%#x]%#x\n", FMC_DATA_NUM, reg);

	reg = fmc_op_cmd1_en(ENABLE) |
	      fmc_op_read_data_en(ENABLE) |
	      FMC_OP_REG_OP_START;
	fmc_write(host, FMC_OP, reg);
	fmc_pr(BT_DBG, "\t||||-Set OP[%#x]%#x\n", FMC_OP, reg);

	fmc_cmd_wait_cpu_finish(host);

	if (memcpy_s(id, MAX_SPI_NOR_ID_LEN, host->iobase, MAX_SPI_NOR_ID_LEN))
		return;

	fmc_pr(BT_DBG, "\t|||*-Read CS: %d ID: %#X %#X %#X %#X %#X %#X\n",
	       cs, id[0], id[1], id[2], id[3], id[4], id[5]);
}

/* Read the Serial Flash Discoverable Parameter area: 5Ah, a 24-bit
 * address and the standard 8 dummy cycles (one byte in this driver). */
int fmc100_read_sfdp(const struct fmc_spi *spi, u_char cs, unsigned int addr,
		     unsigned char *buf, unsigned int len)
{
	unsigned int reg;
	struct fmc_host *host = NULL;

	if (!spi || !spi->host || !buf || !len || len > 0x100)
		return -1;
	host = spi->host;
	if (!host->iobase)
		return -1;

	reg = fmc_cmd_cmd1(SPI_CMD_RD_SFDP);
	fmc_write(host, FMC_CMD, reg);

	reg = op_cfg_fm_cs(cs) | OP_CFG_OEN_EN |
	      op_cfg_addr_num(SPI_NOR_3BYTE_ADDR_LEN) | op_cfg_dummy_num(1);
	fmc_write(host, FMC_OP_CFG, reg);

	fmc_write(host, FMC_ADDRL, addr);

	reg = fmc_data_num_cnt(len);
	fmc_write(host, FMC_DATA_NUM, reg);

	reg = fmc_op_dummy_en(ENABLE) | fmc_op_cmd1_en(ENABLE) |
	      fmc_op_addr_en(ENABLE) | fmc_op_read_data_en(ENABLE) |
	      FMC_OP_REG_OP_START;
	fmc_write(host, FMC_OP, reg);

	fmc_cmd_wait_cpu_finish(host);

	if (memcpy_s(buf, len, host->iobase, len))
		return -1;

	return 0;
}

static int fmc100_reg_erase_one_block(struct spi_flash *spiflash, loff_t offs)
{
	unsigned int regval;
	int ret;

	if (!spiflash) {
		printf("%s:data is NULL, please check input pointer parmeter\n", __func__);
		return -1;
	}

	struct fmc_host *host = spiflash_to_host(spiflash);
	struct fmc_spi *spi = host->curr_op_spi;

	if (!spi) {
		printf("%s:fmc_spi is NULL, please check input pointer parmeter\n", __func__);
		return -1;
	}

	fmc_pr(OP_DBG, "\t\t * Start erase one block, offset:%#llx\n", offs);

	ret = spi->driver->wait_ready(spi);
	if (ret) {
		db_msg("Error: Erase wait ready fail! reg:%d\n", ret);
		return 1;
	}

	spi->driver->write_enable(spi);

	host->set_system_clock(spi->erase, ENABLE);

	regval = fmc_cmd_cmd1(spi->erase->cmd);
	fmc_write(host, FMC_CMD, regval);
	fmc_pr(OP_DBG, "\t\t   Set CMD[%#x]%#x\n", FMC_CMD, regval);

	regval = offs;
	fmc_write(host, FMC_ADDRL, regval);
	fmc_pr(OP_DBG, "\t\t   Set ADDRL[%#x]%#x\n", FMC_ADDRL, regval);

#if !defined(CONFIG_TARGET_HI3516CV200_FAMILY) && \
	!defined(CONFIG_TARGET_HI3516CV300_FAMILY) && \
	!defined(CONFIG_TARGET_HI3519V101_FAMILY)
	regval = op_cfg_fm_cs(spi->chipselect) |
		 OP_CFG_OEN_EN |
		 op_cfg_mem_if_type(spi->erase->iftype) |
		 op_cfg_addr_num(spi->addrcycle) |
		 op_cfg_dummy_num(spi->erase->dummy);
#else
	regval = op_cfg_fm_cs(spi->chipselect) |
		 op_cfg_mem_if_type(spi->erase->iftype) |
		 op_cfg_addr_num(spi->addrcycle) |
		 op_cfg_dummy_num(spi->erase->dummy);
#endif
	fmc_write(host, FMC_OP_CFG, regval);
	fmc_pr(OP_DBG, "\t\t   Set OP_CFG[%#x]%#x\n", FMC_OP_CFG, regval);

	regval = fmc_op_cmd1_en(ENABLE) |
		 fmc_op_addr_en(ENABLE) |
		 FMC_OP_REG_OP_START;
	fmc_write(host, FMC_OP, regval);
	fmc_pr(OP_DBG, "\t\t   Set OP[%#x]%#x\n", FMC_OP, regval);

	fmc_cmd_wait_cpu_finish(host);

	regval = fmc_read(host, FMC_INT);
	if (regval & (FMC_INT_WR_LOCK | FMC_INT_OP_FAIL | FMC_INT_ERR_VALID |
		      FMC_INT_ERR_INVALID | FMC_INT_ERR_ALARM))
		printf("FMC erase err: int=%#x addr=%#x\n", regval,
		       (unsigned int)offs);

	fmc_pr(OP_DBG, "\t\t * End erase one block.\n");

	return 0;
}

#ifndef FMC100_SPI_NOR_SUPPORT_REG_WRITE
static ssize_t fmc100_dma_write(struct spi_flash *spiflash, loff_t to, size_t len,
				const unsigned char *buf)
{
	int result = -EIO;
	struct fmc_host *host = spiflash_to_host(spiflash);
	struct fmc_spi *spi = host->spi;
	unsigned char *fmc_ip = NULL;

	fmc_pr(WR_DBG, "\n\t\t* Start dma write, to:%#llx len:%#lx\n", to, (long)len);

	if (((to + len) > spiflash->size) || (!len)) {
		db_msg("write data out of range or len is zero.\n");
		return -EINVAL;
	}

#ifdef CONFIG_SPI_BLOCK_PROTECT
	if (host->level && (to < host->end_addr)) {
		printf("\nERROR: The DMA write area was locked.\n");
		return -EINVAL;
	}
#endif

	fmc_ip = get_fmc_ip();
	if (*fmc_ip) {
		printf("Warning: FMC IP is busy, Please try again.\n");
		udelay(100); /* delay 100 us */
		return -EBUSY;
	} else {
		fmc_dev_type_switch(FLASH_TYPE_SPI_NOR);
		(*fmc_ip)++;
	}

	if (spi->driver->wait_ready(spi))
		goto fail;

	spi->driver->write_enable(spi);
	host->set_system_clock(spi->write, ENABLE);

#ifndef CONFIG_SYS_DCACHE_OFF
	flush_dcache_range((uintptr_t)buf & ~(ARCH_DMA_MINALIGN - 1),
				ALIGN((uintptr_t)(buf + len), ARCH_DMA_MINALIGN));
#endif

	if (dma_cycle_op(spiflash, RW_OP_WRITE, to, len, buf))
		goto fail;

	result = 0;

	if (fmc_read(host, FMC_INT) & (FMC_INT_WR_LOCK | FMC_INT_OP_FAIL |
			FMC_INT_DMA_ERR | FMC_INT_ERR_VALID |
			FMC_INT_ERR_INVALID | FMC_INT_ERR_ALARM))
		printf("FMC write err: int=%#x to=%#llx\n",
		       fmc_read(host, FMC_INT), to);
fail:
	(*fmc_ip)--;
	fmc_pr(WR_DBG, "\t\t* End dma write.\n");
	return result;
}
#endif

#ifdef FMC100_SPI_NOR_SUPPORT_REG_WRITE
static int fmc100_reg_write_buf(struct fmc_host *host,
				struct fmc_spi *spi, u_int spi_start_addr,
				size_t size, unsigned char *buffer)
{
	int ret;

	if (size > FMC100_DMA_WR_MAX_SIZE)
		db_bug("reg read out of reg range.\n");

	if (spi->driver->wait_ready(spi))
		return 1;

	ret = memcpy_s((char *)host->iobase, size, buffer, size)
	if (ret)
		return -ret;

	spi->driver->write_enable(spi);

	fmc_write(host, FMC_INT_CLR, FMC_INT_CLR_ALL);

	fmc_write(host, FMC_CMD, fmc_cmd_cmd1(spi->write->cmd));

	fmc_write(host, FMC_OP_CFG, op_cfg_fm_cs(spi->chipselect) |
			op_cfg_mem_if_type(spi->write->iftype) | OP_CFG_OEN_EN);

	fmc_write(host, FMC_ADDRL, spi_start_addr);

	fmc_write(host, FMC_OP_CTRL, (op_ctrl_wr_opcode(spi->write->cmd) |
					op_ctrl_dma_op(OP_TYPE_REG) |
					op_ctrl_rw_op(RW_OP_WRITE) |
					OP_CTRL_DMA_OP_READY));

	fmc_cmd_wait_cpu_finish(host);

	return 0;
}

static int write_to_buf(struct fmc_host *host,
			struct fmc_spi *spi,
			loff_t to,
			size_t len,
			const unsigned char *buf)
{
	int num;
	unsigned char *ptr = (unsigned char *)buf;
	int ret = -1;

	if (to & FMC100_DMA_WR_MASK) {
		num = FMC100_DMA_WR_MAX_SIZE - (to & FMC100_DMA_WR_MASK);
		if (num > (int)len)
			num = (int)len;

		while (to >= spi->chipsize) {
			to -= spi->chipsize;
			spi++;
			if (!spi->name)
				db_bug("write memory out of range.\n");

			if (spi->driver->wait_ready(spi))
				return ret;
			host->set_system_clock(spi->write, ENABLE);
		}

		if (fmc100_reg_write_buf(host, spi, to, num, ptr))
			return ret;

		to += num;
		ptr += num;
		len -= num;
	}

	while (len > 0) {
		num = ((len >= FMC100_DMA_WR_MAX_SIZE) ?
				FMC100_DMA_WR_MAX_SIZE : len);
		while (to >= spi->chipsize) {
			to -= spi->chipsize;
			spi++;
			if (!spi->name)
				db_bug("write memory out of range.\n");

			if (spi->driver->wait_ready(spi))
				return ret;
			host->set_system_clock(spi->write, ENABLE);
		}
		if (fmc100_reg_write_buf(host, spi, to, num, ptr))
			return ret;
		to += num;
		ptr += num;
		len -= num;
	}
	return 0;
}

static ssize_t fmc100_reg_write(struct spi_flash *spiflash, loff_t to, size_t len,
				const unsigned char *buf)
{
	int result = -EIO;
	int ret;
	struct fmc_host *host = spiflash_to_host(spiflash);
	struct fmc_spi *spi = host->spi;
	unsigned char *fmc_ip;

	if ((to + len) > spiflash->size) {
		db_msg("write data out of range.\n");
		return -EINVAL;
	}

	if (!len) {
		db_msg("write length is 0.\n");
		return 0;
	}

	if (write_bp_area_check(host, to, len))
		return -EINVAL;

	fmc_ip = get_fmc_ip();
	if (*fmc_ip) {
		printf("Warning: FMC IP is busy, Please try again.\n");
		udelay(100); /* delay 100 us */
		return -EBUSY;
	} else {
		fmc_dev_type_switch(FLASH_TYPE_SPI_NOR);
		(*fmc_ip)++;
	}

	if (spi->driver->wait_ready(spi))
		goto fail;

	host->set_system_clock(spi->write, ENABLE);

	ret = write_to_buf(host, spi, to, len, buf);
	if (ret)
		goto fail;

	result = 0;
fail:
	(*fmc_ip)--;
	return result;
}
#endif /* FMC100_SPI_NOR_SUPPORT_REG_WRITE */

static int fmc100_erase_parm_check(struct spi_flash* const spiflash,
					u32 offset,
					size_t length,
					struct fmc_host** const host,
					struct fmc_spi** const spi)
{
	if (!spiflash) {
		db_msg("Error: spiflash is NULL.\n");
		return -EINVAL;
	}
	*host = spiflash_to_host(spiflash);
	if (!(*host) || !(*host)->spi) {
		db_msg("Error: host or host->sp is NULL.\n");
		return -EINVAL;
	}
	*spi = (*host)->spi;
	if (offset + length > spiflash->size) {
		db_msg("Error: Erase area out of range of mtd.\n");
		return -EINVAL;
	}

	if (offset & ((*spi)->erasesize - 1)) {
		db_msg("Error: Erase start address is not alignment.\n");
		return -EINVAL;
	}

	if (length & ((*spi)->erasesize - 1)) {
		db_msg("Error: Erase length is not alignment.\n");
		return -EINVAL;
	}

#ifdef CONFIG_SPI_BLOCK_PROTECT
	if (((*host)->level) && (offset < (*host)->end_addr)) {
		printf("\nERROR: The erase area was locked.\n");
		return -EINVAL;
	}
#endif

	return 0;
}

int fmc100_reg_erase(struct spi_flash* const spiflash, u32 offset,
				size_t length)
{
	int chip_idx = 0;
	struct fmc_host *host = NULL;
	struct fmc_spi *spi = NULL;
	unsigned char *fmc_ip = NULL;
	int ret;

	ret = fmc100_erase_parm_check(spiflash, offset, length, &host, &spi);
	if (ret)
		return ret;

	fmc_ip = get_fmc_ip();
	if (*fmc_ip) {
		printf("Warning: FMC IP is busy, Please try again.\n");
		udelay(100); /* delay 100 us */
		return -EBUSY;
	} else {
		fmc_dev_type_switch(FLASH_TYPE_SPI_NOR);
		(*fmc_ip)++;
	}

	while (length) {
		if (spi->chipsize <= offset) {
			offset -= (u32)spi->chipsize;
			chip_idx++;
			spi++;
			if ((chip_idx == CONFIG_SPI_NOR_MAX_CHIP_NUM) || (!spi->name)) {
				db_bug("Error: Erase memory out of range.\n");
				(*fmc_ip)--;
				return -1;
			}
		}

		host->curr_op_spi = spi;

		if (fmc100_reg_erase_one_block(spiflash, (loff_t)offset)) {
			(*fmc_ip)--;
			return -1;
		}

		offset += spi->erase->size;
		length -= spi->erase->size;
	}

	(*fmc_ip)--;

	return 0;
}

static void spi_nor_func_hook(struct fmc_host* const host)
{
	struct spi_flash *spi_nor_flash = host->spi_nor_flash;

#ifdef CONFIG_SPI_BLOCK_PROTECT
	host->cmp = BP_CMP_UPDATE_FLAG;
	fmc100_get_bp_lock_level(host);
	spi_nor_flash->lock = fmc100_spi_flash_lock;
#endif
	fmc_pr(BT_DBG, "\t||-Initial spi_flash structure\n");
	spi_nor_flash->name = "fmc";
	spi_nor_flash->erase = fmc100_reg_erase_one_block;
#ifdef FMC100_SPI_NOR_SUPPORT_REG_WRITE
	spi_nor_flash->write = fmc100_reg_write;
#else
	spi_nor_flash->write = fmc100_dma_write;
#endif

#ifdef FMC100_SPI_NOR_SUPPORT_REG_READ
	spi_nor_flash->read = fmc100_reg_read;
#else
	spi_nor_flash->read = fmc100_dma_read;
#endif
}

struct spi_flash *fmc100_spi_nor_scan(struct fmc_host *host)
{
	unsigned char cs;
	if (!host)
		return NULL;

	struct spi_flash *spi_nor_flash = host->spi_nor_flash;
	struct fmc_spi *spi = host->spi;
	struct mtd_info_ex *spi_nor_info = host->spi_nor_info;
	if (!spi_nor_flash || !spi || !spi_nor_info)
		return NULL;
	fmc_pr(BT_DBG, "\t|*-Start Scan SPI nor flash\n");

	spi_nor_flash->size = 0;

	for (cs = 0; cs < CONFIG_SPI_NOR_MAX_CHIP_NUM; cs++)
		host->spi[cs].host = host;

	fmc_pr(BT_DBG, "\t||-Initial mtd_info_ex structure\n");
	if (memset_s(spi_nor_info, sizeof(struct mtd_info_ex), 0, sizeof(struct mtd_info_ex)))
		return NULL;

	if (!fmc_spi_nor_probe(spi_nor_info, spi)) {
#ifndef CONFIG_SPI_NOR_QUIET_TEST
		printf("Can't find a valid spi nor flash chip.\n");
#endif
		return NULL;
	}

	if (spi->addrcycle == SPI_NOR_4BYTE_ADDR_LEN) {
		host->set_host_addr_mode(host, ENABLE);
		fmc_pr(AC_DBG, "\t* Controller entry 4-byte mode.\n");
	}

	spi_nor_func_hook(host);

#ifdef CONFIG_DTR_MODE_SUPPORT
	if (spi->dtr_mode_support) {
		int ret;

		host->dtr_training_flag = 0;
		/* setting DTR mode dummy and traning */
		ret = spi_dtr_dummy_training_set(host, ENABLE);
		/* If training setting fail, must reset back to SDR mode,
		 * Note: logic auto turn on DTR when read
		 *       auto turn off DTR when write and erase */
		if (ret) {
			printf("Reset to STR mode.\n");
			/* switch DTR mode to SDR mode */
			fmc_dtr_mode_ctrl(spi, DISABLE);
			spi_dtr_to_sdr_switch(spi);
			spi_dtr_dummy_training_set(host, DISABLE);
		}
	}
#endif

	fmc_pr(BT_DBG, "\t|*-Found SPI nor flash: %s\n", spi_nor_info->name);

	return spi_nor_flash;
}

static void fmc100_set_host_addr_mode(struct fmc_host* const host, int enable)
{
	unsigned int regval = fmc_read(host, FMC_CFG);

	/* 1: SPI_NOR_ADDR_MODE_4_BYTES 0: SPI_NOR_ADDR_MODE_3_BYTES */
	if (enable)
		regval |= SPI_NOR_ADDR_MODE_MASK;
	else
		regval &= ~SPI_NOR_ADDR_MODE_MASK;

	fmc_write(host, FMC_CFG, regval);
}

static int fmc100_host_init(struct fmc_host *host)
{
	unsigned int reg, flash_type;

	fmc_pr(BT_DBG, "\t|||*-Start SPI Nor host init\n");

	host->regbase = (void *)CONFIG_FMC_REG_BASE;
	host->iobase = (void *)CONFIG_FMC_BUFFER_BASE;
	host->curr_op_spi = NULL;

	reg = fmc_read(host, FMC_CFG);
	fmc_pr(BT_DBG, "\t||||-Get CFG[%#x]%#x\n", FMC_CFG, reg);
	flash_type = (reg & FLASH_SEL_MASK) >> FLASH_SEL_SHIFT;
	if (flash_type != FLASH_TYPE_SPI_NOR) {
		db_msg("Error: Flash type isn't SPI Nor. reg: %#x\n", reg);
		return -ENODEV;
	}

	if ((reg & OP_MODE_MASK) == OP_MODE_BOOT) {
		reg |= fmc_cfg_op_mode(OP_MODE_NORMAL);
		fmc_pr(BT_DBG, "\t||||-Controller enter normal mode\n");
		fmc_write(host, FMC_CFG, reg);
		fmc_pr(BT_DBG, "\t||||-Set CFG[%#x]%#x\n", FMC_CFG, reg);
	}

	host->set_system_clock = fmc_set_fmc_system_clock;
	host->set_host_addr_mode = fmc100_set_host_addr_mode;

	reg = timing_cfg_tcsh(CS_HOLD_TIME) |
	      timing_cfg_tcss(CS_SETUP_TIME) |
	      timing_cfg_tshsl(CS_DESELECT_TIME);
	fmc_write(host, FMC_SPI_TIMING_CFG, reg);
	fmc_pr(BT_DBG, "\t||||-Set TIMING[%#x]%#x\n", FMC_SPI_TIMING_CFG, reg);

	fmc_pr(BT_DBG, "\t|||*-End SPI Nor host init\n");

	return 0;
}

int fmc100_spi_nor_init(struct fmc_host *host)
{
	int ret;
	if (!host) {
		db_msg("Error: host is NULL, please check input parameter\n");
		return -1;
	}

#ifdef CONFIG_DTR_MODE_SUPPORT
	unsigned int regval = fmc_read(host, FMC_GLOBAL_CFG);
	if ((regval & (1 << DTR_MODE_REQUEST_SHIFT)) == DISABLE) {
		if (memcpy_s((void *)CONFIG_SYS_TEXT_BASE_ORI, DTR_TRAINING_CMP_LEN,
					(void *)FMC_MEM_BASE, DTR_TRAINING_CMP_LEN)) {
			return -1;
		}
	}
#endif
	fmc_pr(BT_DBG, "\t||*-Start fmc100 SPI Nor init\n");

	fmc_pr(BT_DBG, "\t|||-FMC100 host structure init\n");
	ret = fmc100_host_init(host);
	if (ret) {
		db_msg("Error: SPI Nor host init failed, result: %d\n", ret);
		return ret;
	}

	fmc_pr(BT_DBG, "\t|||-Set default system clock, Enable controller\n");
	if (host->set_system_clock)
		host->set_system_clock(NULL, ENABLE);

	fmc_pr(BT_DBG, "\t||*-End fmc100 SPI Nor init\n");

	return ret;
}

#ifdef CONFIG_SPI_BLOCK_PROTECT

/*
 * Register bits that lock the part down. Clearing covers the status
 * register locks (SRP0/SRP1), the block protect fields and WPS; QE, the
 * OTP/LB bits and the read-only status bits are left alone. The warning
 * only looks at what actually protects the array: BP4..BP0 and CMP
 * guard the blocks, WPS hands them to the per-block lock bits, while
 * SRP0/SRP1 by themselves only lock the status register.
 */
#define SPI_NOR_SR2_CLEAR_MASK	0x41	/* CMP | SRP1 */
#define SPI_NOR_SR3_WPS_MASK	0x04	/* WPS */
#define SPI_NOR_SR1_WARN_MASK	0x7c	/* BP4..BP0 */
#define SPI_NOR_SR2_WARN_MASK	0x40	/* CMP */

/* Macronix has one status register: bit 6 is QE, BP stops at BP3. */
#define SPI_NOR_MXIC_SR_CLEAR_MASK	0xbc	/* SRWD | BP3..BP0 */
#define SPI_NOR_MXIC_SR_WARN_MASK	0x3c	/* BP3..BP0 */

static void fmc100_send_cmd(struct fmc_host *host, struct fmc_spi *spi,
			    unsigned char cmd)
{
	unsigned int reg;

	reg = fmc_cmd_cmd1(cmd);
	fmc_write(host, FMC_CMD, reg);

	reg = op_cfg_fm_cs(spi->chipselect) | OP_CFG_OEN_EN;
	fmc_write(host, FMC_OP_CFG, reg);

	reg = fmc_op_cmd1_en(ENABLE) | FMC_OP_REG_OP_START;
	fmc_write(host, FMC_OP, reg);

	fmc_cmd_wait_cpu_finish(host);
}

static void fmc100_write_status_reg(struct fmc_host *host, struct fmc_spi *spi,
				    unsigned char cmd, unsigned char val)
{
	unsigned int reg;

	spi->driver->write_enable(spi);

	writeb(val, host->iobase);

	reg = fmc_cmd_cmd1(cmd);
	fmc_write(host, FMC_CMD, reg);

	reg = op_cfg_fm_cs(spi->chipselect) | OP_CFG_OEN_EN;
	fmc_write(host, FMC_OP_CFG, reg);

	reg = fmc_data_num_cnt(SPI_NOR_SR_LEN);
	fmc_write(host, FMC_DATA_NUM, reg);

	reg = fmc_op_cmd1_en(ENABLE) | fmc_op_write_data_en(ENABLE) |
		FMC_OP_REG_OP_START;
	fmc_write(host, FMC_OP, reg);

	fmc_cmd_wait_cpu_finish(host);
	spi->driver->wait_ready(spi);
}

/*
 * Macronix does not share the Winbond register map the general path assumes,
 * and its opcodes mean something else: 0x35 is EQIO (enter QPI), 0x15 is
 * RDCR, whose bit 2 is ODS2 (set by default, so it reads as WPS), and 0x11
 * does not exist. WREN followed by that 0x11 leaves WEL set for Linux, whose
 * QE write then fails its read-back ("spi nor register fail!", -EIO).
 * Use the opcodes this family has. GBULK only acts with the OTP WPSEL set.
 */
static void fmc100_mxic_unlock(struct fmc_host *host)
{
	struct fmc_spi *spi = host->spi;
	unsigned char sr, cr;

	sr = spi_general_get_flash_register_raw(spi, SPI_CMD_RDSR);
	cr = spi_general_get_flash_register_raw(spi, SPI_CMD_RDCR_MX);

	printf("SPI Nor: SR=0x%02x CR=0x%02x\n", sr, cr);

	spi->driver->write_enable(spi);
	fmc100_send_cmd(host, spi, SPI_CMD_GBULK);
	spi->driver->wait_ready(spi);

	if (sr != 0xff && (sr & SPI_NOR_MXIC_SR_CLEAR_MASK)) {
		printf("SPI Nor: unlocked SR 0x%02x -> 0x%02x\n", sr,
		       sr & ~SPI_NOR_MXIC_SR_CLEAR_MASK);
		fmc100_write_status_reg(host, spi, SPI_CMD_WRSR,
					sr & ~SPI_NOR_MXIC_SR_CLEAR_MASK);
	}

	fmc100_send_cmd(host, spi, SPI_CMD_WRDI);

	sr = spi_general_get_flash_register_raw(spi, SPI_CMD_RDSR);
	if (sr != 0xff && (sr & SPI_NOR_MXIC_SR_WARN_MASK))
		printf("SPI Nor: still protected (SR=0x%02x), erase and write"
		       " will be discarded\n", sr);
}

/* Try to remove whatever write protection the part came with, whatever
 * the vendor: WPS/per-block locks, the status register locks and the
 * BP/CMP fields. */
void fmc100_global_unlock(struct fmc_host *host)
{
	struct fmc_spi *spi = host->spi;
	const unsigned char *id = host->spi_nor_info->ids;
	const int sr2f = openipc_spinor_sr2(id[0], id[1]);
	const int wps = openipc_spinor_wps(id[0], id[1]);
	const unsigned char mask = openipc_spinor_sr1_mask(sr2f, id[0], id[1],
							   id[2]);
	unsigned char sr1, sr2 = 0, sr3 = 0;
	unsigned int reg;

	/*
	 * The controller can drive WP# itself, and the GSL that a production
	 * Hi3516CV610 boots from (image_tool/input/gsl-20250416.bin) leaves
	 * that on. With WP# low, a part whose SRWD/SRP is set ignores every
	 * status register write: the unlocks below do nothing, and Linux's
	 * bsp-sfc, which never clears it either, fails its status register
	 * read-back in spi_nor_scan() and gives up on the flash ("spi nor
	 * register fail!", -EIO), so there is no root to mount. Release it
	 * first; erase and write go through the same protection.
	 */
	reg = fmc_read(host, FMC_GLOBAL_CFG);
	if (reg & FMC_GLOBAL_CFG_WP_ENABLE)
		fmc_write(host, FMC_GLOBAL_CFG, reg & ~FMC_GLOBAL_CFG_WP_ENABLE);

	if (host->spi_nor_info->ids[0] == MID_MXIC) {
		fmc100_mxic_unlock(host);
		return;
	}

	/* FMC_STATUS carries more than the flash status byte, so read the
	 * registers through the plain command path. */
	sr1 = spi_general_get_flash_register_raw(spi, SPI_CMD_RDSR);
	if (sr2f)
		sr2 = spi_general_get_flash_register_raw(spi, SPI_CMD_RDSR2);
	if (wps)
		sr3 = spi_general_get_flash_register_raw(spi, SPI_CMD_RDSR3);

	printf("SPI Nor: SR1=0x%02x SR2=0x%02x SR3=0x%02x\n", sr1, sr2, sr3);

	/*
	 * With WPS set the BP bits are out of circuit and the per-block
	 * lock bits protect the array; they power up locked, so only the
	 * global block unlock clears them. It has to be issued while WPS
	 * is still set, since that is the only mode in which the bits
	 * exist.
	 */
	if (sr3 != 0xff && (sr3 & SPI_NOR_SR3_WPS_MASK)) {
		spi->driver->write_enable(spi);
		fmc100_send_cmd(host, spi, SPI_CMD_GBULK);
		spi->driver->wait_ready(spi);
		printf("SPI Nor: unlocked SR3 0x%02x -> 0x%02x (WPS)\n", sr3,
		       sr3 & ~SPI_NOR_SR3_WPS_MASK);
		fmc100_write_status_reg(host, spi, SPI_CMD_WRSR3,
					sr3 & ~SPI_NOR_SR3_WPS_MASK);
	}

	if (sr1 != 0xff && (sr1 & mask)) {
		printf("SPI Nor: unlocked SR1 0x%02x -> 0x%02x\n", sr1,
		       sr1 & ~mask);
		fmc100_write_status_reg(host, spi, SPI_CMD_WRSR, sr1 & ~mask);
	}

	if (sr2 != 0xff && (sr2 & SPI_NOR_SR2_CLEAR_MASK)) {
		printf("SPI Nor: unlocked SR2 0x%02x -> 0x%02x\n", sr2,
		       sr2 & ~SPI_NOR_SR2_CLEAR_MASK);
		fmc100_write_status_reg(host, spi, SPI_CMD_WRSR2,
					sr2 & ~SPI_NOR_SR2_CLEAR_MASK);
	}

	/* An opcode the part does not have leaves WEL set for Linux. */
	fmc100_send_cmd(host, spi, SPI_CMD_WRDI);

	/*
	 * None of the writes above can report a refusal, and a part that
	 * stayed locked answers every erase and write with OK while
	 * discarding it. Read the protection back and say so instead.
	 */
	sr1 = spi_general_get_flash_register_raw(spi, SPI_CMD_RDSR);
	if (sr2f)
		sr2 = spi_general_get_flash_register_raw(spi, SPI_CMD_RDSR2);
	if (wps)
		sr3 = spi_general_get_flash_register_raw(spi, SPI_CMD_RDSR3);
	if ((sr1 != 0xff && (sr1 & mask & SPI_NOR_SR1_WARN_MASK)) ||
	    (sr2 != 0xff && (sr2 & SPI_NOR_SR2_WARN_MASK)) ||
	    (sr3 != 0xff && (sr3 & SPI_NOR_SR3_WPS_MASK)))
		printf("SPI Nor: still protected (SR1=0x%02x SR2=0x%02x"
		       " SR3=0x%02x), erase and write will be discarded\n",
		       sr1, sr2, sr3);
}

void spi_lock_update_address(struct fmc_host *host)
{
	unsigned int lock_level_max, erasesize, chipsize;
	unsigned char mid = host->spi_nor_info->ids[0];
	struct fmc_spi *spi = host->spi;

	if (!host->level) {
		host->end_addr = 0;
		fmc_pr(BP_DBG, "all blocks is unlocked.\n");
		return;
	}

	chipsize = spi->chipsize;
	erasesize = spi->erasesize;
	lock_level_max = host->spi_nor_flash[0].bp_level_max;

	switch (mid) {
	case MID_MXIC:
		if (spi->chipsize == _2M) {
			if ((host->level != lock_level_max) &&
			   (host->level != 1))
				host->end_addr = chipsize - (erasesize <<
					(lock_level_max - host->level - 1));
			else
				host->end_addr = chipsize;
			return;
		}

		if (spi->chipsize != _8M)
			break;
	/* general case */
	case MID_ESMT:
		/* this case is for ESMT and MXIC 8M devices */
		if (host->level != lock_level_max)
			host->end_addr = chipsize - (erasesize  << (lock_level_max - host->level));
		else
			host->end_addr = chipsize;
		return;
	case MID_CFEON:
		if (host->level != lock_level_max)
			host->end_addr = chipsize - (erasesize << (host->level - 1));
		else
			host->end_addr = chipsize;
		return;
	default:
		break;
	}

	/* general case */
	host->end_addr = chipsize >> (lock_level_max - host->level);
}

static void bp_lock_addr_updata(struct fmc_host *host,
				struct fmc_spi *spi,
				unsigned char mid)
{
	unsigned int lock_level_max;

	if (host->cmp == BP_CMP_UPDATE_FLAG) {
		/* get the max block protect level of current manufacture ID */
		if (host->bp_num == BP_NUM_4) {
			lock_level_max = lock_level_max(host->bp_num) - BP_NUM_5;
			/* just for MXIC(16M), the max lock level is 9 */
			if ((mid == MID_MXIC) && (spi->chipsize == _16M))
				lock_level_max--;
		} else {
			lock_level_max = lock_level_max(host->bp_num);
		}

		host->spi_nor_flash[0].bp_level_max = lock_level_max;
		fmc_pr(BP_DBG, "Get the max bp level: [%d]\n", lock_level_max);

		spi_lock_update_address(host);
		if (host->end_addr)
			printf("Spi is locked. lock address[0 => %#x]\n",
			       host->end_addr);
	}
}

void fmc100_get_bp_lock_level(struct fmc_host *host)
{
	struct fmc_spi *spi = host->spi;
	unsigned char mid = host->spi_nor_info->ids[0];

	fmc_pr(BP_DBG, "Get manufacturer ID: [%#x]\n", mid);

	fmc100_global_unlock(host);

	/* Assume no protection until the BP table says otherwise, so an
	 * ID without an entry is not read through a stale mask. */
	host->bp_num = BP_NUM_3;
	host->level = 0;

	/* match the manufacture ID to get the block protect info */
	switch (mid) {
	case MID_FM:
	case MID_XTX:
	case MID_SK:
	case MID_PUYA:
	case MID_GD:
	case MID_ESMT:
	case MID_CFEON:
	case MID_SPANSION:
		host->bp_num = BP_NUM_3;
		host->level = fmc100_bp_to_level(host);
		break;
	case MID_WINBOND:
		if (spi->chipsize <= _16M) {
			host->bp_num = BP_NUM_3;
			host->level = fmc100_bp_to_level(host);
		} else {
			host->bp_num = BP_NUM_4;
			host->level = fmc100_bp_to_level(host);
		}
		break;
	case MID_MXIC:
		if (spi->chipsize <= _8M) {
			host->bp_num = BP_NUM_3;
			host->level = fmc100_bp_to_level(host);
		} else {
			host->bp_num = BP_NUM_4;
			host->level = fmc100_bp_to_level(host);
		}
		break;
	case MID_MICRON:
	case MID_PARAGON:
		return;
	default:
		goto usage;
	}

	/* this branch only for initialization */
	bp_lock_addr_updata(host, spi, mid);

	return;
usage:
	db_msg("Error:The ID: %#x isn't in the BP table,\n", mid);
	db_msg("Current device can't not protect\n");
}

unsigned short fmc100_set_spi_lock_info(struct fmc_host *host)
{
	unsigned short val;
	unsigned char mid = host->spi_nor_info->ids[0];
	struct fmc_spi *spi = host->spi;

	fmc_pr(BP_DBG, "Get manufacturer ID: [%#x]\n", mid);

	/* match the manufacture ID to get the block protect set info */
	switch (mid) {
	case MID_SPANSION:
		val = fmc100_handle_bp_rdcr_info(host, SPI_CMD_RDCR);
		break;
	case MID_MXIC:
		if (spi->chipsize < _16M)
			val = fmc100_handle_bp_rdsr_info(host, SPI_CMD_RDSR);
		else
			val = fmc100_handle_bp_rdcr_info(host,
							   SPI_CMD_RDCR_MX);
		break;
	case MID_FM:
	case MID_XTX:
	case MID_SK:
	case MID_PUYA:
	case MID_GD:
	case MID_ESMT:
	case MID_CFEON:
	case MID_WINBOND:
		val = fmc100_handle_bp_rdsr_info(host, SPI_CMD_RDSR);
		break;
	default:
		goto usage;
	}

	return val;
usage:
	db_msg("Error: The manufacture ID is change,\n Pleaer check!!\n");
	db_msg("Error: The ID: %#x isn't in the BP table,\n", mid);
	return 1;
}

unsigned short fmc100_handle_bp_rdcr_info(struct fmc_host *host, u_char cmd)
{
	unsigned char status, config;
	struct fmc_spi *spi = host->spi;
	unsigned char mid = host->spi_nor_info->ids[0];

	/* this macro definition is for determining the writing length */
	host->bt_loc = BT_LOC_RDCR;
	spi->driver->wait_ready(spi);

	/* get the block protect B/P info in config register */
	config = spi_general_get_flash_register(spi, cmd);
	fmc_pr(BP_DBG, "Get Config Register[%#x]\n", config);

	/* the location of T/B bit in config register is different.
	 SPANSION is 5th and the MXIC(16/32M) is 3th */
	if (mid == MID_SPANSION) {
		config = spi_bp_bottom_rdcr_set_s(config);
		fmc_pr(BP_DBG, "Set Config Register[%#x]\n", config);
	} else {
		config = spi_bp_bottom_rdcr_set(config);
		fmc_pr(BP_DBG, "Set Config Register[%#x]\n", config);
	}

	/* get the block protect level info in status register */
	status = spi_general_get_flash_register(spi, SPI_CMD_RDSR);
	fmc_pr(BP_DBG, "Get Status Register[%#x]\n", status);

	return ((unsigned short)config << SPI_NOR_CR_SHIFT) | status;
}

unsigned short fmc100_handle_bp_rdsr_info(struct fmc_host *host,
				u_char cmd)
{
	unsigned char val;
	struct fmc_spi *spi = host->spi;
	unsigned char mid = host->spi_nor_info->ids[0];

	/* this macro definition is for determining the writing length */
	host->bt_loc = BT_LOC_RDSR;
	spi->driver->wait_ready(spi);

	/* get the block protect level and B/T info in status register */
	val = spi_general_get_flash_register(spi, cmd);
	fmc_pr(BP_DBG, "Get Status Register[%#x]\n", val);
	if (mid == MID_CFEON)
		val &= spi_bp_bottom_rdsr_set_0(host->bp_num);
	else
		val |= spi_bp_bottom_rdsr_set_1(host->bp_num);
	fmc_pr(BP_DBG, "Set Config Register[%#x]\n", val);

	return val;
}

static void fmc100_set_bp_val(struct fmc_host *host, unsigned short val)
{
	unsigned int reg;
	struct fmc_spi *spi = host->spi;

	reg = fmc_read(host, FMC_GLOBAL_CFG);
	if (reg & FMC_GLOBAL_CFG_WP_ENABLE) {
		fmc_pr(BP_DBG, " Hardware protected enable!, reg[%#x]\n", reg);
		reg &= ~FMC_GLOBAL_CFG_WP_ENABLE;
		fmc_write(host, FMC_GLOBAL_CFG, reg);
		val &= ~SPI_NOR_SR_SRWD_MASK;
		fmc_pr(BP_DBG, "Disable SR[%d]:SRWD and WP#\n",
				SPI_NOR_SR_SRWD_SHIFT);
	}

	if (host->bt_loc == BT_LOC_RDSR) {
		writeb(val, host->iobase);
		fmc_pr(BP_DBG, "Write IO[%p]%#x\n", host->iobase,
				*(unsigned char *)host->iobase);
	} else {
		writew(val, host->iobase);
		fmc_pr(BP_DBG, "Write IO[%p]%#x\n", host->iobase,
				*(unsigned short *)host->iobase);
	}

	reg = fmc_cmd_cmd1(SPI_CMD_WRSR);
	fmc_write(host, FMC_CMD, reg);
	fmc_pr(BP_DBG, " Set CMD[%#x]%#x\n", FMC_CMD, reg);

	reg = op_cfg_fm_cs(spi->chipselect) | OP_CFG_OEN_EN;
	fmc_write(host, FMC_OP_CFG, reg);
	fmc_pr(BP_DBG, " Set OP_CFG[%#x]%#x\n", FMC_OP_CFG, reg);

	if (host->bt_loc == BT_LOC_RDSR)
		reg = fmc_data_num_cnt(SPI_NOR_SR_LEN);
	else
		reg = fmc_data_num_cnt(SPI_NOR_SR_LEN + SPI_NOR_CR_LEN);

	fmc_write(host, FMC_DATA_NUM, reg);
	fmc_pr(BP_DBG, " Set DATA_NUM[%#x]%#x\n", FMC_DATA_NUM, reg);

	reg = fmc_op_cmd1_en(ENABLE) 		|
		fmc_op_write_data_en(ENABLE) 	|
		FMC_OP_REG_OP_START;
	fmc_write(host, FMC_OP, reg);
	fmc_pr(BP_DBG, " Set OP[%#x]%#x\n", FMC_OP, reg);
}

static void fmc100_set_bp_level(struct fmc_host *host, unsigned char level)
{
	unsigned char old_level;
	unsigned short val;
	struct fmc_spi *spi = host->spi;
	unsigned char mid = host->spi_nor_info->ids[0];

	fmc_pr(BP_DBG, "* Start BP bottom level %d\n", level);

	val = fmc100_set_spi_lock_info(host);
	old_level = host->level;
	fmc_pr(BP_DBG, "  Read CR:SR[%#x]\n", val);

	if (old_level != level) {
		if (host->bp_num == BP_NUM_3)
			val &= ~SPI_NOR_SR_BP_MASK_3;
		else
			val &= ~SPI_NOR_SR_BP_MASK_4;
		val |= level << SPI_NOR_SR_BP0_SHIFT;
		fmc_pr(BP_DBG, "Set Status Register[%#x]\n", val);
	} else {
		fmc_pr(BP_DBG, "NOTES: old_level[%#x] = level[%#x]\n",
		       old_level, level);
		return;
	}

	if (((mid == MID_ESMT) || ((mid == MID_MXIC)
				&& (spi->chipsize < _16M))) && (level == 0)) {
		val &= spi_bp_bottom_rdsr_set_0(host->bp_num);
		fmc_pr(BP_DBG, "set level = 0[PB3 = 0]:[%#x]\n", val);
	}

	spi->driver->write_enable(spi);
	fmc100_set_bp_val(host, val);
	fmc_cmd_wait_cpu_finish(host);
	fmc_pr(BP_DBG, "* Set BP level end.\n");
}

void fmc100_spi_lock(struct fmc_host *host, unsigned char level)
{
	unsigned char current_level;
	if (!host || !host->spi || !host->spi->host || !host->iobase)
		return;
	fmc100_set_bp_level(host, level);

	/* check if we have set successfully or not */
	current_level = fmc100_bp_to_level(host);
	if (current_level != level) {
		db_msg("Error: Current lock level: %d, but set value: %d\n",
		       current_level, level);
		return;
	}

	host->level = level;
	spi_lock_update_address(host);

	if (host->end_addr)
		printf("Spi is locked. lock address[0 => %#x]\n",
		       host->end_addr);

	return;
}

unsigned char fmc100_bp_to_level(struct fmc_host *host)
{
	unsigned char val;
	unsigned char level;
	struct fmc_spi *spi = host->spi;

	spi->driver->wait_ready(spi);
	val = spi_general_get_flash_register(spi, SPI_CMD_RDSR);
	fmc_pr(BP_DBG, "Get Status Register[%#x]\n", val);

	fmc_pr(BP_DBG, "the bp_num[%d]\n", host->bp_num);

	if (host->bp_num == BP_NUM_3)
		level = (val & SPI_NOR_SR_BP_MASK_3) >> SPI_NOR_SR_BP0_SHIFT;
	else
		level = (val & SPI_NOR_SR_BP_MASK_4) >> SPI_NOR_SR_BP0_SHIFT;

	fmc_pr(BP_DBG, "the current level[%d]\n", level);

	return level;
}
#endif /* CONFIG_SPI_BLOCK_PROTECT */

#ifdef CONFIG_DTR_MODE_SUPPORT
int spi_dtr_dummy_training_set(struct fmc_host *host, int dtr_en)
{
	struct fmc_spi *spi = host->spi;
	int ret;
	unsigned int regval;

	switch (spi->dtr_cookie) {
	case DTR_MODE_SET_ODS:
		if (spi->driver->dtr_set_device)
			spi->driver->dtr_set_device(spi, dtr_en);
		break;
	case DTR_MODE_SET_NONE:
	default:
		break;
	}

	regval = fmc_read(host, FMC_GLOBAL_CFG);
	if ((regval & (1 << DTR_MODE_REQUEST_SHIFT)) != DISABLE) {
		host->dtr_training_flag = 1;
		fmc_pr(DTR_DB, " * dtr already enable,skip training.\n");
	}
	/* disable DTR mode without training */
	/* dtr dummy training is done, return it */
	if ((host->dtr_training_flag == 1) || (dtr_en == DISABLE))
		return 0;

	/* enable DTR mode and set sample point */
	fmc_dtr_mode_ctrl(spi, ENABLE);

	/* set training */
	ret = spi_dtr_training(host);
	if (ret) {
		fmc_pr(DTR_DB, " * Set dtr training fail.\n");
		return 1;
	}
	fmc_pr(DTR_DB, "* Set dtr and dummy end.\n");
	return 0;
}

static int select_sample_point(unsigned char *status, int len)
{
	int ix;
	unsigned int p_count = 0;
	unsigned int p_temp = 0;
	unsigned int reg = 0;

	if (len <= 0)
		return 0;

	/* select the best smaple point */
	for (ix = 0; ix < len;) {
		if (status[ix] == 1) {
			p_count++;
			ix++;
			if ((status[ix] == 0) && (p_count > p_temp)) {
				p_temp = p_count;
				p_count = 0;
				reg = ix - ((p_temp + 1) >> 1);
				fmc_pr(DTR_DB, "the sample point choice: %#x\n", reg);
				break;
			}
			continue;
		}
		ix++;
	}
	return reg;
}

/* In fmc100_spi_nor_init, copy the data starting from address 0 in the SPI NOR flash
 * to CONFIG_SYS_TEXT_BASE_ORI. The length of the copied data is DTR_TRAINING_CMP_LEN.
 * Used for data comparison during DTR TRAINING.
 */
static int training_read_process(struct fmc_spi *spi,
					unsigned char *buf)
{
	int ret;

#ifndef CONFIG_SYS_DCACHE_OFF
	invalidate_dcache_range((uintptr_t)buf & ~(ARCH_DMA_MINALIGN - 1),
				ALIGN((uintptr_t)(buf + DTR_TRAINING_CMP_LEN), ARCH_DMA_MINALIGN));
#endif

	fmc100_dma_transfer(spi, 0x0, buf, RW_OP_READ, DTR_TRAINING_CMP_LEN);

#ifndef CONFIG_SYS_DCACHE_OFF
	invalidate_dcache_range((uintptr_t)buf & ~(ARCH_DMA_MINALIGN - 1),
				ALIGN((uintptr_t)(buf + DTR_TRAINING_CMP_LEN), ARCH_DMA_MINALIGN));
#endif

	ret = memcmp((const void *)buf,
			(const void *)CONFIG_SYS_TEXT_BASE_ORI,
			DTR_TRAINING_CMP_LEN);

	return ret;
}


static int dtr_training_handle(struct fmc_host *host)
{
	int ret;
	int ix;
	unsigned int reg = 0;
	unsigned int regval;
	unsigned char *buf = NULL;
	unsigned char status[DTR_TRAINING_POINT_NUM] = {0};
	struct fmc_spi *spi = host->spi;

	spi->driver->wait_ready(spi);

	/* set div 4 clock */
	host->set_system_clock(spi->read, ENABLE);
	buf = memalign(CONFIG_SYS_CACHELINE_SIZE, DTR_TRAINING_CMP_LEN);
	if (!buf)
		return -1;

	/* start training to check every sample point */
	regval = fmc_read(host, FMC_GLOBAL_CFG);
	for (ix = 0; ix < DTR_TRAINING_POINT_NUM; ix++) {
		regval = dtr_training_point_clr(regval);
		regval |= (ix << DTR_TRAINING_POINT_MASK);
		fmc_pr(DTR_DB, " setting the dtr training point:%d\n", ix);
		fmc_write(host, FMC_GLOBAL_CFG, regval);
		fmc_pr(DTR_DB, " Set dtr_training[%#x]%#x\n",
		       FMC_GLOBAL_CFG, regval);
		/* read */
		ret = training_read_process(spi, buf);
		if (ret == 0) {
			/* Just to reduce the use of variables, no other reasion */
			reg = 1;
			status[ix] = 1; /* like */
			fmc_pr(DTR_DB, " status[%d] = 1\n", ix);
		}
		if (!reg && (ix == DTR_TRAINING_POINT_NUM - 1))
			goto fail_training;
	}

	kfree(buf);

	/* select the best smaple point */
	reg = 0;
	reg = select_sample_point(status, DTR_TRAINING_POINT_NUM);

	/* to set the best sample point */
	regval = dtr_training_point_clr(regval);
	regval |= (reg << DTR_TRAINING_POINT_MASK);
	fmc_pr(DTR_DB, " set the sample point[%#x]%#x\n",
	       FMC_GLOBAL_CFG, regval);
	fmc_write(host, FMC_GLOBAL_CFG, regval);

	/* training handle end */
	return regval;

fail_training:
	printf("Cannot find an useful sample point.\n");
	kfree(buf);
	return -1;
}

unsigned int spi_dtr_training(struct fmc_host *host)
{
	int reg, cur_reg;

	fmc_pr(DTR_DB, "DTR traiining start ...\n");
	/* DTR traiining start */
	reg = dtr_training_handle(host);
	if (reg == -1) {
		host->dtr_training_flag = 0;
		printf("DTR traiining fail.\n");
		return 1;
	}
	fmc_pr(DTR_DB, "* DTR traiining end.\n");
	cur_reg = fmc_read(host, FMC_GLOBAL_CFG);
	/* to check whether training is done */
	if (cur_reg == reg) {
		host->dtr_training_flag = 1;
		fmc_pr(DTR_DB, "* Set dtr_training success.\n");
		return 0;
	}
	return 1;
}

void fmc_dtr_mode_ctrl(struct fmc_spi *spi, int dtr_en)
{
	unsigned int regval;
	struct fmc_host *host = (struct fmc_host *)spi->host;

	host->dtr_mode_en = dtr_en;
	regval = fmc_read(host, FMC_GLOBAL_CFG);
	if (dtr_en == ENABLE) {
		/* enable DTR mode and set the DC value */
		regval |= (1 << DTR_MODE_REQUEST_SHIFT);
		fmc_write(host, FMC_GLOBAL_CFG, regval);
		fmc_pr(DTR_DB, " enable dtr mode[%#x]%#x\n",
		       FMC_GLOBAL_CFG, regval);
	} else {
		/* disable DTR mode */
		regval &= (~(1 << DTR_MODE_REQUEST_SHIFT));
		fmc_write(host, FMC_GLOBAL_CFG, regval);
		fmc_pr(DTR_DB, " disable dtr mode[%#x]%#x\n",
		       FMC_GLOBAL_CFG, regval);
	}
}

void fmc_check_spi_dtr_support(struct fmc_spi *spi, u_char *ids, int len)
{
	unsigned char manu_id;
	unsigned char dev_id;

	if (len < 2)
		return;

	manu_id = ids[0];
	dev_id = ids[1];

	spi->dtr_mode_support = 0;
	spi->dtr_cookie = DTR_MODE_SET_NONE;

	switch (manu_id) {
	case MID_MXIC:
		if (spi_mxic_check_spi_dtr_support(spi)) {
			spi->dtr_cookie = DTR_MODE_SET_ODS;
			goto dtr_on;
		}
		break;
	case MID_WINBOND:
		/* Device ID: 0x70 means support DTR Mode for Winbond */
		if (dev_id == DEVICE_ID_SUPPORT_DTR_WINBOND) {
			spi->dtr_mode_support = 1;
			goto dtr_on;
		}
		break;
	default:
		break;
	}

	fmc_pr(DTR_DB, "The Double Transfer Rate Read Mode isn't supported.\n");
	return;

dtr_on:
	fmc_pr(FMC_INFO, "The Double Transfer Rate Read Mode is supported.\n");
}
#endif /* CONFIG_DTR_MODE_SUPPORT */

void fmc100_op_reg(struct fmc_spi *spi, unsigned char opcode,
				unsigned int len, unsigned char optype)
{
	struct fmc_host *host = NULL;
	u32 regval;

	if (!spi || !spi->host)
		return;

	host = (struct fmc_host *)spi->host;
	regval = fmc_cmd_cmd1(opcode);
	fmc_write(host, FMC_CMD, regval);

	regval = fmc_data_num_cnt(len);
	fmc_write(host, FMC_DATA_NUM, regval);

	regval = op_cfg_fm_cs(spi->chipselect) | OP_CFG_OEN_EN;
	fmc_write(host, FMC_OP_CFG, regval);

	regval = fmc_op_cmd1_en(ENABLE) | FMC_OP_REG_OP_START | optype;
	fmc_write(host, FMC_OP, regval);

	fmc_cmd_wait_cpu_finish(host);
}

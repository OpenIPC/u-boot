/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * A SPI NOR over 16 MiB behind a driver with 3-byte addresses: the chip's
 * extended address register (C5h, C8h) holds address bits 31:24. The driver
 * gives set and get and fills in its mtd as for a small chip;
 * openipc_spinor_bank_init() then puts itself in front of read, write and
 * erase. The register is 0 again after every operation: boot ROMs and
 * loaders read from there after a reset that does not power the chip down.
 * Where that failed, nothing is read or written until it is set again.
 */
#ifndef __OPENIPC_SPINOR_BANK_H
#define __OPENIPC_SPINOR_BANK_H

#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/mtd/mtd.h>
#include <linux/sizes.h>
#include <openipc-spinor.h>

#define OPENIPC_CMD_WREAR	0xC5
#define OPENIPC_CMD_RDEAR	0xC8

#define OPENIPC_BANK_UNKNOWN	0xff

struct openipc_spinor_bank {
	u8 now;
	size_t left;	/* of a write, after the piece the driver is given */
	int (*set)(u8 bank);
	int (*get)(void);
	int (*read)(struct mtd_info *mtd, loff_t from, size_t len,
		    size_t *retlen, u_char *buf);
	int (*write)(struct mtd_info *mtd, loff_t to, size_t len,
		     size_t *retlen, const u_char *buf);
	int (*erase)(struct mtd_info *mtd, struct erase_info *instr);
};

static struct openipc_spinor_bank openipc_bank;

static int openipc_bank_select(u8 bank)
{
	int ret;

	if (openipc_bank.now == bank)
		return 0;
	ret = openipc_bank.set(bank);
	openipc_bank.now = ret ? OPENIPC_BANK_UNKNOWN : bank;
	return ret;
}

static int openipc_bank_end(int ret)
{
	int end = openipc_bank_select(0);

	return ret ? ret : end;
}

static int openipc_bank_read(struct mtd_info *mtd, loff_t from, size_t len,
			     size_t *retlen, u_char *buf)
{
	*retlen = 0;
	if (from < 0 || from > mtd->size || len > mtd->size - from)
		return -EINVAL;
	while (len) {
		u32 addr = from & (SZ_16M - 1);
		size_t n = min_t(size_t, len, SZ_16M - addr), done = 0;
		u8 bank = from >> 24;
		int ret = openipc_bank_select(bank);

		if (!ret)
			ret = openipc_bank.read(mtd, addr, n, &done, buf);
		ret = openipc_bank_end(ret);
		*retlen += done;
		if (ret || done != n)
			return ret;
		from += n;
		buf += n;
		len -= n;
	}
	return 0;
}

static int openipc_bank_write(struct mtd_info *mtd, loff_t to, size_t len,
			      size_t *retlen, const u_char *buf)
{
	*retlen = 0;
	if (to < 0 || to > mtd->size || len > mtd->size - to)
		return -EINVAL;
	while (len) {
		u32 addr = to & (SZ_16M - 1);
		size_t n = min_t(size_t, len, SZ_16M - addr), done = 0;
		u8 bank = to >> 24;
		int ret = openipc_bank_select(bank);

		openipc_bank.left = len - n;
		if (!ret)
			ret = openipc_bank.write(mtd, addr, n, &done, buf);
		openipc_bank.left = 0;
		ret = openipc_bank_end(ret);
		*retlen += done;
		if (ret || done != n)
			return ret;
		to += n;
		buf += n;
		len -= n;
	}
	return 0;
}

static int openipc_bank_erase(struct mtd_info *mtd, struct erase_info *instr)
{
	u64 at = instr->addr, len = instr->len;

	if (at > mtd->size || len > mtd->size - at)
		return -EINVAL;
	while (len) {
		struct erase_info part = *instr;
		u8 bank = at >> 24;
		int ret = openipc_bank_select(bank);

		part.addr = at & (SZ_16M - 1);
		part.len = min_t(u64, len, SZ_16M - part.addr);
		part.fail_addr = part.addr;
		if (!ret)
			ret = openipc_bank.erase(mtd, &part);
		ret = openipc_bank_end(ret);
		instr->state = ret ? MTD_ERASE_FAILED : part.state;
		if (ret) {
			instr->fail_addr = part.fail_addr;
			if (part.fail_addr != MTD_FAIL_ADDR_UNKNOWN)
				instr->fail_addr += (u64)bank << 24;
			return ret;
		}
		at += part.len;
		len -= part.len;
	}
	return 0;
}

static bool openipc_bank_sticks(u8 bank)
{
	openipc_bank.now = OPENIPC_BANK_UNKNOWN;
	return !openipc_bank_select(bank) && openipc_bank.get() == bank;
}

/* The chip's size; past 16 MiB only if the register is really there */
static u32 openipc_spinor_bank_size(u32 jedec, bool quiet,
				    int (*set)(u8 bank), int (*get)(void))
{
	u32 size = openipc_spinor_size(jedec);

	openipc_bank.set = set;
	openipc_bank.get = get;
	openipc_bank.now = 0;
	if (!size) {
		if (!quiet)
			printf("SF: JEDEC %06x: size unknown, taking 8 MiB\n",
			       jedec);
		return SZ_8M;
	}
	if (size <= SZ_16M)
		return size;
	if (openipc_bank_sticks(1) && openipc_bank_sticks(0))
		return size;
	openipc_bank.now = OPENIPC_BANK_UNKNOWN;
	openipc_bank_select(0);
	if (!quiet)
		printf("SF: JEDEC %06x: %u MiB, but only the first 16 can be reached\n",
		       jedec, size >> 20);
	return SZ_16M;
}

static void openipc_spinor_bank_init(struct mtd_info *mtd)
{
	if (mtd->size <= SZ_16M && !openipc_bank.now)
		return;
	openipc_bank.read = mtd->_read;
	openipc_bank.write = mtd->_write;
	openipc_bank.erase = mtd->_erase;
	mtd->_read = openipc_bank_read;
	mtd->_write = openipc_bank_write;
	mtd->_erase = openipc_bank_erase;
}

#endif

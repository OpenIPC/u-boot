// SPDX-License-Identifier: GPL-2.0+
/* Host test: every NOR size, and a chip over 16 MiB behind 3-byte addresses */
#include <stdlib.h>
#include <string.h>
#include <linux/types.h>
#include <openipc-spinor-bank.h>

static u8 *chip, bank;
static u32 chip_size;
static bool has_ear, fail_op, fail_zero, unknown_addr;
static size_t limit, left;

#define CHECK(c) do { \
	if (!(c)) { \
		printf("FAIL line %d: %s\n", __LINE__, #c); \
		exit(1); \
	} \
} while (0)

static int set(u8 b)
{
	if (fail_zero && !b)
		return -EIO;
	if (has_ear)
		bank = b;
	return 0;
}

static int get(void)
{
	return has_ear ? bank : 0xff;
}

static u8 *at(u64 a, size_t len)
{
	CHECK(a + len <= SZ_16M);
	return chip + ((((u64)bank << 24) + a) & (chip_size - 1));
}

static int rd(struct mtd_info *m, loff_t a, size_t len, size_t *done, u_char *b)
{
	if (fail_op)
		return -EIO;
	if (limit && len > limit)
		len = limit;
	memcpy(b, at(a, len), len);
	*done = len;
	return 0;
}

static int wr(struct mtd_info *m, loff_t a, size_t len, size_t *done,
	      const u_char *b)
{
	if (fail_op)
		return -EIO;
	left = openipc_bank.left;
	if (limit && len > limit)
		len = limit;
	memcpy(at(a, len), b, len);
	*done = len;
	return 0;
}

static int er(struct mtd_info *m, struct erase_info *i)
{
	if (fail_op) {
		if (unknown_addr)
			i->fail_addr = MTD_FAIL_ADDR_UNKNOWN;
		return -EIO;
	}
	memset(at(i->addr, i->len), 0xff, i->len);
	i->state = MTD_ERASE_DONE;
	return 0;
}

static void run(u8 cap, u32 size)
{
	const u32 n = 0x20000;
	struct mtd_info m = { size, rd, wr, er };
	struct erase_info e = { .addr = size - n, .len = n };
	u8 *a = malloc(n), *b = malloc(n);
	size_t done;
	u32 i, off;

	chip = calloc(1, size);
	chip_size = size;
	bank = 0;
	CHECK(openipc_spinor_bank_size(0xc84000 | cap, true, set, get) == size);
	CHECK(!bank);
	openipc_spinor_bank_init(&m);
	for (i = 0; i < n; i++)
		a[i] = i * 7 + (i >> 8);
	for (off = SZ_16M - n / 2; off < size - n / 2; off += SZ_16M) {
		CHECK(!m._write(&m, off, n, &done, a) && done == n && !bank);
		CHECK(!memcmp(chip + off, a, n));
		CHECK(!m._read(&m, off, n, &done, b) && done == n && !bank);
		CHECK(!memcmp(a, b, n));
		e.addr = off;
		e.state = 0;
		CHECK(!m._erase(&m, &e) && !bank);
		CHECK(e.state == MTD_ERASE_DONE);
		for (i = 0; i < n; i++)
			CHECK(chip[off + i] == 0xff);
		CHECK(!chip[off - 1] && !chip[off + n]);
	}
	for (i = 0; i < 0x40000; i++)
		CHECK(!chip[i]);
	if (size > SZ_16M) {
		CHECK(m._read(&m, size - 1, 2, &done, b) == -EINVAL);
		CHECK(m._write(&m, size, 1, &done, b) == -EINVAL);
		e.addr = size;
		CHECK(m._erase(&m, &e) == -EINVAL);
		fail_op = true;
		e.addr = size - n;
		CHECK(m._read(&m, size - 1, 1, &done, b) == -EIO && !bank);
		CHECK(m._write(&m, size - 1, 1, &done, b) == -EIO && !bank);
		CHECK(m._erase(&m, &e) == -EIO && !bank);
		CHECK(e.fail_addr == size - n && e.state == MTD_ERASE_FAILED);
		unknown_addr = true;
		CHECK(m._erase(&m, &e) == -EIO);
		CHECK(e.fail_addr == (u64)MTD_FAIL_ADDR_UNKNOWN);
		fail_op = unknown_addr = false;

		limit = 100;
		off = SZ_16M - n / 2;
		CHECK(!m._write(&m, off, n, &done, a) && done == 100);
		CHECK(left == n / 2);
		CHECK(!m._read(&m, off, n, &done, b) && done == 100);
		limit = 0;

		fail_zero = true;
		CHECK(m._read(&m, SZ_16M, 1, &done, b) == -EIO && bank);
		CHECK(m._read(&m, 0, 1, &done, b) == -EIO);
		CHECK(m._write(&m, 0, 1, &done, a) == -EIO);
		e.addr = 0;
		CHECK(m._erase(&m, &e) == -EIO);
		CHECK(openipc_spinor_bank_size(cap, true, set, get) == SZ_16M);
		m = (struct mtd_info){ SZ_16M, rd, wr, er };
		openipc_spinor_bank_init(&m);
		CHECK(m._write(&m, 0, 1, &done, a) == -EIO);
		fail_zero = false;
		CHECK(!m._read(&m, 0, 1, &done, b) && !bank);
		for (i = 0; i < 0x40000; i++)
			CHECK(!chip[i]);
		has_ear = false;
		CHECK(openipc_spinor_bank_size(cap, true, set, get) == SZ_16M);
		has_ear = true;
	}
	free(chip);
	free(a);
	free(b);
}

int main(void)
{
	int cap;

	has_ear = true;
	for (cap = 0; cap < 0x100; cap++) {
		u32 want = cap >= 0x10 && cap <= 0x1c ? 1U << cap :
			   cap >= 0x20 && cap <= 0x22 ? 1U << (cap - 6) : 0;

		CHECK(openipc_spinor_size(cap) == want);
	}
	CHECK(openipc_spinor_size(0x19) == 32U << 20);
	CHECK(openipc_spinor_bank_size(0xc84000, true, set, get) == SZ_8M);
	for (cap = 0x15; cap <= 0x1b; cap++)
		run(cap, 1U << cap);
	run(0x20, 64U << 20);
	printf("spinor-bank: ok\n");
	return 0;
}

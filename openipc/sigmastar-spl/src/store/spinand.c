/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "load.h"
#include "nand.h"
#include "../../xz/xz_config.h"

#define FSP(n)		REG(SOC_FSP, n)
#define FSP8(n)		(REG(SOC_FSP, 0) + ((n) << 1) - ((n) & 1))
#define QSPI(n)		REG(SOC_QSPI, n)
#define BDMA(n)		REG(BDMA0, n)

#define FSP_TX		0xC0
#define FSP_RX		0xCA
#define FSP_MAX		10
#define FSP_RUN		0x0007

#define CS_SOFT		0x01
#define CS_HIGH		0x02
#define ADDR_2		0x0800
#define DUMMY_ON	0x1000

#define BDMA_FROM_SPI	0x4035
#define BDMA_IMI	0x2000
#define BDMA_BUSY	0x0002
#define BDMA_IS_DONE	0x0008
#define BDMA_CLEAR	0x001C
#define DMA_MIN		64
#define DMA_ALIGN	16

#define CMD_READ	0x0B
#define CMD_FEATURE	0x0F
#define CMD_PAGE	0x13
#define CMD_FEATURE_SET	0x1F
#define CMD_ID		0x9F
#define CMD_DIE		0xC2
#define CMD_RESET	0xFF

#define FEATURE_CONFIG	0xB0
#define CONFIG_BUF	0x08
#define CONFIG_ECC	0x10
#define FEATURE_STATUS	0xC0
#define STATUS_BUSY	0x01
#define STATUS_E_FAIL	0x04
#define STATUS_P_FAIL	0x08
#define STATUS_ECC	0x30
#define STATUS_ECC_BAD	0x20
#define ID_WINBOND	0xEF

#define POLL_TICKS	60
#define POLL_US		10
#define PLANE_COLUMN	0x1000

struct nand nand;

void __attribute__((weak)) soc_nand_setup(void)
{
	soc_nor_setup();
}

void __attribute__((weak)) soc_nand_clock(uint8_t mhz)
{
	soc_nor_clock(mhz);
}

int __attribute__((weak)) soc_nand_ecc(void)
{
	return 0;
}

static void cs(int high)
{
	if (SOC_NAND_SOFT_CS)
		rmw8(QSPI(0x0A), CS_HIGH, high ? CS_HIGH : 0);
}

static int transfer(const uint8_t *tx, uint32_t n, uint8_t *rx, uint32_t m)
{
	uint32_t i;
	int ret;

	cs(0);
	w16(FSP(0x6C), FSP_RUN);
	w16(FSP(0x75), 0);
	w16(FSP(0x76), 0);
	for (i = 0; i < n; i++)
		w8(FSP8(FSP_TX + i), tx[i]);
	w16(FSP(0x6A), n);
	w16(FSP(0x6B), m);
	w16(FSP(0x6D), 1);
	ret = wait_bit(FSP(0x6E), 1, 100 * TICKS_1MS);
	for (i = 0; !ret && i < m; i++)
		rx[i] = r8(FSP8(FSP_RX + i));
	w16(FSP(0x6F), 1);
	w16(FSP(0x6A), 0);
	w16(FSP(0x6B), 0);
	cs(1);
	if (ret)
		print("FSP timed out\r\n");
	return ret ? -1 : 0;
}

int nand_send(const uint8_t *tx, uint32_t n)
{
	return transfer(tx, n, 0, 0);
}

int nand_feature(uint8_t reg, uint8_t *v)
{
	uint8_t tx[2] = { CMD_FEATURE, reg };

	return transfer(tx, 2, v, 1);
}

int nand_feature_set(uint8_t reg, uint8_t v)
{
	uint8_t tx[3] = { CMD_FEATURE_SET, reg, v };

	return nand_send(tx, 3);
}

/* the ready bit has to be seen twice */
int nand_wait(uint8_t *status)
{
	uint32_t left = nand.busy_us;
	unsigned int ready = 0;
	uint8_t v;

	for (;;) {
		if (nand_feature(FEATURE_STATUS, &v))
			return NAND_NO_CHIP;
		if (v & STATUS_BUSY)
			ready = 0;
		else if (ready++)
			break;
		delay_ticks(POLL_TICKS);
		if (left <= POLL_US) {
			print("NAND stays busy\r\n");
			return NAND_TIMEOUT;
		}
		left -= POLL_US;
	}
	if (status)
		*status = v;
	return v & STATUS_P_FAIL ? 5 : v & STATUS_E_FAIL ? 4 : 0;
}

int nand_feature_change(const struct nand_op *f, int set)
{
	uint8_t old, v;

	if (!f->len || !f->value)
		return 0;
	nand_wait(0);
	if (nand_feature(f->addr, &old))
		return -1;
	v = set ? old | f->value : old & ~f->value;
	if (v == old)
		return 0;
	if (nand_feature_set(f->addr, v))
		return -1;
	return nand_wait(0) < NAND_TIMEOUT ? 0 : -1;
}

void nand_die(uint32_t page)
{
	uint32_t first = nand.more && nand.more->flags & NAND_MULTI_DIES ?
			 nand.more->die_size & -(uint32_t)nand.pages :
			 (uint32_t)nand.pages * nand.blocks / 2;
	uint8_t tx[2] = { CMD_DIE, page >= first };

	if (nand.dies < 2 || nand.die == tx[1])
		return;
	if (nand.more)
		tx[0] = nand.more->die.cmd;
	nand.die = tx[1];
	nand_send(tx, 2);
}

uint32_t nand_column(uint32_t page, int writing)
{
	if (!(page & nand.pages))
		return 0;
	if (nand.more && nand.more->flags & NAND_PLANE_SELECT)
		return (writing ? nand.more->program.addr : nand.more->read.addr) & 0xFFFF;
	return nand.planes > 1 ? PLANE_COLUMN : 0;
}

static int ecc_by_record(uint8_t status)
{
	const struct nand_profile *m = nand.more;
	uint8_t v = status & m->ecc.mask;

	if (!v)
		return NAND_OK;
	if (v == m->ecc.bad || (m->ecc.type & NAND_ECC_RESERVED_BAD && v == m->ecc.reserved))
		return NAND_BAD_DATA;
	if (m->ecc.type & (NAND_ECC_THRESHOLD | NAND_ECC_BITFLIP)) {
		uint16_t bits = m->ecc.flips.value;

		if (nand_feature(m->ecc.flips.addr, &v))
			return NAND_NO_CHIP;
		if (m->ecc.type & NAND_ECC_THRESHOLD ? (bits & ~v) != 0 :
						       (v & bits) < m->ecc.limit)
			return NAND_OK;
	}
	return NAND_CORRECTED;
}

static int ecc_result(void)
{
	uint8_t status;
	int ret = nand_wait(&status);

	if (ret >= NAND_TIMEOUT)
		return ret;
	if (nand.soc_ecc)
		return NAND_OK;
	if (nand.more && nand.more->ecc.on)
		ret = ecc_by_record(status);
	else if ((status & STATUS_ECC) == STATUS_ECC_BAD)
		ret = NAND_BAD_DATA;
	else
		ret = status & STATUS_ECC ? NAND_CORRECTED : NAND_OK;
	if (CFG_NAND_SCRUB && ret == NAND_CORRECTED)
		nand.corrected = 1;
	return ret;
}

int nand_page_open(uint32_t page)
{
	uint8_t tx[4] = { CMD_PAGE, page >> 16, page >> 8, page };

	nand_die(page);
	return nand_send(tx, 4) ? NAND_NO_CHIP : ecc_result();
}

static void qspi_mode(uint8_t cmd, uint8_t dummy)
{
	uint16_t mode = 0;

	switch (cmd) {
	case 0x0B: mode = 0x01; break;
	case 0x3B: mode = 0x02; break;
	case 0xBB: mode = 0x03; break;
	case 0x6B: mode = 0x0A; break;
	case 0xEB: mode = 0x0B; break;
	}
	w16(QSPI(0x7D), dummy ? ADDR_2 | DUMMY_ON : ADDR_2);
	if (dummy)
		w16(QSPI(0x70), (dummy - 1) | 0x10);
	w16(QSPI(0x72), mode);
}

static int bdma_idle(void)
{
	uint32_t start = ticks();

	while (r16(BDMA(0x01)) & BDMA_BUSY)
		if (ticks() - start > 100 * TICKS_1MS)
			return -1;
	return 0;
}

static int read_bdma(uint32_t column, uint32_t to, uint32_t len)
{
	int ret;

	cs(0);
	qspi_mode(nand.read, nand.dummy);
	ret = bdma_idle();
	if (!ret) {
		w16(BDMA(0x01), BDMA_CLEAR);
		w16(BDMA(0x00), 0);
		w16(BDMA(0x02), BDMA_FROM_SPI);
		if (to >> 28 == 0xA) {
			w16(BDMA(0x03), BDMA_IMI);
			to &= 0x0FFFFFFF;
		} else {
			w16(BDMA(0x03), 0);
			to -= DRAM_BASE;
		}
		w16(BDMA(0x04), column);
		w16(BDMA(0x05), 0);
		if (SOC_NAND_LONG_DMA) {
			w16(BDMA(0x1A), 0);
			w16(BDMA(0x1B), 0);
		}
		w16(BDMA(0x06), to);
		w16(BDMA(0x07), to >> 16);
		w16(BDMA(0x08), len);
		w16(BDMA(0x09), len >> 16);
		w16(BDMA(0x00), 1);
		ret = wait_bit(BDMA(0x01), BDMA_IS_DONE, ((len >> 10) + 10) * TICKS_1MS);
	}
	if (ret)
		print("BDMA timed out\r\n");
	qspi_mode(0, 8);
	cs(1);
	return ret ? -1 : 0;
}

int nand_cache_read(uint32_t column, uint32_t to, uint32_t len)
{
	uint32_t n;

	for (; len; column += n, to += n, len -= n) {
		uint8_t tx[4] = { CMD_READ, column >> 8, column, 0 };

		if (!nand.no_dma && len >= DMA_MIN && !((column | to) & (DMA_ALIGN - 1))) {
			n = len & ~(DMA_MIN - 1);
			if (read_bdma(column, to, n))
				return -1;
			continue;
		}
		n = len < FSP_MAX ? len : FSP_MAX;
		if (!nand.no_dma && !((column ^ to) & (DMA_ALIGN - 1)) &&
		    n > DMA_ALIGN - (to & (DMA_ALIGN - 1)))
			n = DMA_ALIGN - (to & (DMA_ALIGN - 1));
		if (transfer(tx, 4, (uint8_t *)to, n))
			return -1;
	}
	return 0;
}

int nand_page_read(uint32_t page, uint32_t column, uint32_t to, uint32_t len)
{
	int ret = nand_page_open(page);

	if (nand.soc_ecc)
		return ret < NAND_TIMEOUT ? nand_ecc_read(page, column, to, len) : ret;
	if (nand_cache_read(column | nand_column(page, 0), to, len))
		return NAND_NO_CHIP;
	return ret;
}

/* the first spare byte of the block's first page; a page that does not answer passes */
int nand_block_bad(uint32_t block)
{
	uint8_t mark = 0xFF;

	return nand_page_read(block * nand.pages, nand.page, (uint32_t)&mark, 1) < NAND_TIMEOUT &&
	       mark != 0xFF;
}

#if CFG_NAND_CONTINUOUS
static void run_wait(void)
{
	const struct nand_op *f = &nand.more->run_busy;
	uint32_t left = nand.busy_us;
	uint8_t v;

	while (left-- && !nand_feature(f->addr, &v) && v & f->value)
		;
}

static void run_command(const struct nand_op *op, uint32_t page)
{
	uint8_t tx[4] = { op->cmd, page >> 16, page >> 8, page };

	nand_send(tx, op->addr_len ? 4 : 1);
	if (nand.more->run_flags & NAND_RUN_BUSY_NEXT)
		run_wait();
	nand_wait(0);
}

static int run_cache(uint32_t page, uint32_t to, uint32_t count)
{
	const uint8_t flags = nand.more->run_flags;
	const uint8_t reset = CMD_RESET;
	uint32_t i;
	int ret = nand_page_open(page);

	for (i = 0; i < count && ret < NAND_BAD_DATA; i++) {
		int last = i + 1 == count;

		run_command(last ? &nand.more->run_last : &nand.more->run_next, page + i + 1);
		if (nand_cache_read(nand_column(page + i, 0),
				    to + (i << nand.page_shift), nand.page))
			return NAND_NO_CHIP;
		if (flags & NAND_RUN_BUSY_READ)
			run_wait();
		ret = ecc_result();
	}
	if (flags & NAND_RUN_RESET && (nand_send(&reset, 1) || nand_wait(0) >= NAND_TIMEOUT))
		return NAND_NO_CHIP;
	return ret;
}

static int run_buf0(uint32_t page, uint32_t to, uint32_t count)
{
	const struct nand_profile *m = nand.more;
	const uint8_t read = nand.read, dummy = nand.dummy;
	int ret;

	nand_feature_change(&m->run_last, m->run == NAND_RUN_BLOCK);
	nand.read = m->run_next.cmd;
	nand.dummy = m->run_next.dummy;
	ret = nand_page_open(page);
	if (ret < NAND_BAD_DATA) {
		if (read_bdma(nand_column(page, 0), to, count << nand.page_shift))
			ret = NAND_NO_CHIP;
		else
			ret = ecc_result();
	}
	nand.read = read;
	nand.dummy = dummy;
	nand_feature_change(&m->run_last, m->run != NAND_RUN_BLOCK);
	return ret;
}

static int read_run(uint32_t page, uint32_t to, uint32_t count)
{
	if (count < 2 || !nand.more || nand.soc_ecc || nand.no_dma || nand.dies > 1 ||
	    to & (DMA_ALIGN - 1))
		return -1;
	if (nand.more->run == NAND_RUN_CACHE)
		return run_cache(page, to, count);
	if (nand.more->run == NAND_RUN_BUF0 || nand.more->run == NAND_RUN_BLOCK)
		return run_buf0(page, to, count);
	return -1;
}
#endif

static uint32_t read_block(uint32_t page, uint32_t to, uint32_t len)
{
	uint32_t room = (nand.pages - (page & (nand.pages - 1))) << nand.page_shift, done = 0, n;

	if (len > room)
		len = room;
#if CFG_NAND_CONTINUOUS
	n = len >> nand.page_shift;
	switch (read_run(page, to, n)) {
	case NAND_OK:
	case NAND_CORRECTED:
		done = n << nand.page_shift;
		page += n;
	}
#endif
	for (; done < len; done += n, page++) {
		n = len - done < nand.page ? len - done : nand.page;
		if (nand_page_read(page, 0, to + done, n) > NAND_CORRECTED) {
			print("NAND page ");
			print_hex(page, 6);
			print(" does not read\r\n");
			break;
		}
	}
	return done;
}

/* len bytes from at on, over bad blocks, up to at + limit; returns how many came */
uint32_t nand_read(uint32_t at, uint32_t limit, uint32_t to, uint32_t len)
{
	uint32_t page = at >> nand.page_shift, column = at & (nand.page - 1), done = 0, n, want;
	uint32_t end = (at + limit + nand.page - 1) >> nand.page_shift;

	while (done < len && page < end) {
		if (nand_block_bad(nand_block_of(page))) {
			print("bad block ");
			print_hex(nand_block_of(page), 4);
			print("\r\n");
			page = (page | (nand.pages - 1)) + 1;
			continue;
		}
		if (column) {
			n = nand.page - column < len ? nand.page - column : len;
			if (nand_page_read(page++, column, to, n) > NAND_CORRECTED)
				break;
			column = 0;
			done = n;
			continue;
		}
		want = len - done;
		if (want > (end - page) << nand.page_shift)
			want = (end - page) << nand.page_shift;
		if (want > (nand.pages - (page & (nand.pages - 1))) << nand.page_shift)
			want = (nand.pages - (page & (nand.pages - 1))) << nand.page_shift;
		n = read_block(page, to + done, want);
		done += n;
		if (n < want)
			break;
		page = (page | (nand.pages - 1)) + 1;
	}
	return done;
}

static void unlock(const struct nand_profile *m)
{
	if (!(m->flags & NAND_ALL_LOCK))
		return;
	nand_die(0);
	nand_feature_change(&m->blocks, 0);
	if (!(m->flags & NAND_MULTI_DIES))
		return;
	nand_die(m->die_size);
	nand_feature_change(&m->blocks, 0);
	nand_die(0);
}

void nand_setup_by_record(void)
{
	const struct nand_profile *m = nand.more;

	if (!m) {
		uint8_t v, on = CONFIG_ECC | (nand.id[0] == ID_WINBOND ? CONFIG_BUF : 0);

		if (!nand_feature(FEATURE_CONFIG, &v) && (v & on) != on)
			nand_feature_set(FEATURE_CONFIG, v | on);
		nand.no_dma = nand.info && nand.info->no_dma;
		soc_nand_clock(nand.info ? nand.info->mhz : 54);
		return;
	}
	if (m->set[0] && m->set[2]) {
		nand_feature_set(m->set[2], m->set[3]);
		nand_wait(0);
		if (m->set[4]) {
			nand_feature_set(m->set[4], m->set[5]);
			nand_wait(0);
		}
	}
	if (m->flags & NAND_NEED_QE)
		nand_feature_change(&m->quad, 1);
	if (m->ecc.type & NAND_ECC_THRESHOLD)
		nand_feature_change(&m->ecc.threshold, 1);
	if (m->run == NAND_RUN_BUF0)
		nand_feature_change(&m->run_last, 1);
	unlock(m);
	soc_nand_clock(nand.info->mhz);
	if (m->busy_us)
		nand.busy_us = m->busy_us;
	nand.read = m->read.cmd;
	nand.dummy = m->read.dummy;
	nand.program = m->program.cmd;
	nand.random = m->random.cmd;
	nand.no_dma = nand.info->no_dma;
}

static int8_t ready;

static int nand_init(void)
{
	const uint8_t reset = CMD_RESET, id[2] = { CMD_ID, 0 };
	int found;

	if (ready)
		return ready < 0 ? -1 : 0;
	ready = -1;

	xz_crc32_init();
	nand.read = CMD_READ;
	nand.dummy = 8;
	nand.program = 0x02;
	nand.random = 0x84;
	nand.no_dma = 1;
	nand.busy_us = 1000000;
	soc_nand_setup();
	if (SOC_NAND_SOFT_CS)
		rmw8(QSPI(0x0A), 0, CS_SOFT);
	cs(1);
	qspi_mode(0, 8);
	if (nand_send(&reset, 1) || nand_wait(0) >= NAND_TIMEOUT ||
	    transfer(id, 2, nand.id, sizeof(nand.id)))
		return -1;
	print("NAND ");
	print_hex(nand.id[0] << 16 | nand.id[1] << 8 | nand.id[2], 6);
	if (!nand.id[0] || nand.id[0] == 0xFF) {
		print("\r\n");
		return -1;
	}
	nand_geometry(0);
	nand.soc_ecc = soc_nand_ecc();
	found = nand_record_find();
	nand_setup_by_record();
	print(found ? ", not in the table" : ", in the table");
	print(", page ");
	print_hex(nand.page, 4);
	print(", read ");
	print_hex(nand.read, 2);
	print("\r\n");
#if CFG_NAND_TABLE_UPDATE
	if (nand.list_block)
		nand_record_store(nand.list_block);
#endif
	ready = 1;
	return 0;
}

static int nand_extent_read(const struct extent *e, uint32_t from, uint32_t to, uint32_t len)
{
	uint32_t at = e->at, end = e->at + e->size;

	if (from + len > e->size)
		return -1;
	for (; from >= 1u << nand.block_shift && at < end; at += 1 << nand.block_shift)
		if (!nand_block_bad(at >> nand.block_shift))
			from -= 1 << nand.block_shift;
	if (at >= end)
		return -1;
#if CFG_NAND_SCRUB
	if (!from)
		nand_scrub_resume(e);
#endif
	nand.corrected = 0;
	if (nand_read(at + from, end - at - from, to, len) != len)
		return -1;
#if CFG_NAND_SCRUB
	if (nand.corrected && at == e->at && !from)
		nand_scrub(e, to, len);
#endif
	return 0;
}

const struct store nand_store = {
	.name = "NAND",
	.init = nand_init,
	.find = parts_pni_find,
	.read = nand_extent_read,
};

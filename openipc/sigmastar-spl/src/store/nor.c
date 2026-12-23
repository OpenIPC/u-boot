/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "load.h"
#include "../../xz/xz_config.h"

#define FSP(n)		REG(SOC_FSP, n)
#define FSP8(n)		(REG(SOC_FSP, 0) + ((n) << 1) - ((n) & 1))
#define QSPI(n)		REG(SOC_QSPI, n)
#define BDMA(n)		REG(BDMA0, n)

#define FSP_TX		0xC0
#define FSP_TX_HIGH	0xE0
#define FSP_RX		0xCA
#define FSP_TX_LOW_MAX	10
#define FSP_TX_MAX	15
#define FSP_RX_MAX	10
#define FSP_RUN		0x0007
#define FSP_DMA_MAX	0x800
#define FSP_DMA_ON	0x1000

#define CS_SOFT		0x01
#define CS_HIGH		0x02

#define WIRES_1		0
#define WIRES_4		1
#define WIRES_2		2

#define BDMA_FROM_SPI	0x4035
#define BDMA_TO_FSP	0x2B40
#define BDMA_IMI	0x2000
#define BDMA_BUSY	0x0002
#define BDMA_IS_DONE	0x0008
#define BDMA_CLEAR	0x001C
#define DMA_MIN		64
#define DMA_ALIGN	16

#define CMD_WRSR	0x01
#define CMD_PROGRAM	0x02
#define CMD_RDSR	0x05
#define CMD_WREN	0x06
#define CMD_FAST_READ	0x0B
#define CMD_RDSR3	0x15
#define CMD_ERASE_4K	0x20
#define CMD_RDSR2	0x35
#define CMD_RESET_ON	0x66
#define CMD_RESET	0x99
#define CMD_RDID	0x9F
#define CMD_WREAR	0xC5
#define CMD_ERASE_64K	0xD8

#define SR_BUSY		0x01
#define SR_WEL		0x02
#define BUSY_POLL	120
#define MIB16		0x1000000

#define IMI_BASE	0xA0000000u
#define TABLE_ENTRY	0xA0010000u
#define TABLE_POINTER	0x0008
#ifdef SOC_NOR_NRI
#define TABLE_NEW	0x1000
#define TABLE_STEP	0x800
#define TABLE_END	0x40000
#define ENTRY_AT	0x100
#define ENTRY_SIZE	0x300
#define ENTRY_STEP	0x400
#define ENTRY_MAX	128
#else
#define TABLE_DEFAULT	0x20000
#define TABLE_NEW	0x2000
#define TABLE_STEP	0x1000
#define TABLE_END	0x10000
#define ENTRY_SIZE	0x140
#define ENTRY_CRC_LEN	0x12C
#define EXTRA_SIZE	0x100
#endif

struct sr_field {
	uint8_t cmd;
	uint32_t which;
	uint8_t addr_len, dummy;
	uint16_t len, value;
};

struct protection {
	struct sr_field complement, top_bottom, blocks, srp0, srp1;
};

struct flash_entry {
#ifdef SOC_NOR_NRI
	uint8_t magic[4];
	uint32_t crc;
#else
	uint8_t magic[16];
#endif
	uint8_t id_len, id[15];
	uint8_t mhz;
	uint16_t page, sector;
	uint32_t block, size, busy_us;
	uint8_t flags[4];
	uint32_t extra;
	struct protection now, clear;
	uint8_t has_quad;
	struct sr_field quad_now, quad_on;
	struct sr_field read, program;
#ifdef SOC_NOR_NRI
	uint8_t vendor[16], part[32], rest[0x1B8];
#else
	uint8_t vendor[12];
	uint32_t crc;
	uint8_t part[16];
#endif
};

_Static_assert(sizeof(struct flash_entry) == ENTRY_SIZE, "flash table layout");

#ifdef SOC_NOR_NRI
static const uint8_t table_magic[] = "NRIF";
static const uint8_t parts_magic[] = "SSTARSEMICIS0001";
#else
static const uint8_t table_magic[] = "MSTARSEMIUSFDCIS";
#endif

static struct {
	uint8_t read, dummy, program, no_dma;
	uint32_t busy_us;
} flash = { CMD_FAST_READ, 8, CMD_PROGRAM, 1, 1000000 };

static void cs(int high)
{
	rmw8(QSPI(0x0A), CS_HIGH, high ? CS_HIGH : 0);
}

static void wires(uint8_t mode)
{
	w8(FSP(0x75), mode);
}

static uint8_t wires_of(uint8_t cmd)
{
	switch (cmd) {
	case 0x32:
	case 0x38:
	case 0x6B:
	case 0xEB:
		return WIRES_4;
	case 0x3B:
	case 0xBB:
		return WIRES_2;
	default:
		return WIRES_1;
	}
}

static void fsp_open(void)
{
	w16(FSP(0x6C), FSP_RUN);
	w8(FSP(0x75) + 1, 0);
	w16(FSP(0x76), 0);
}

static int fsp_run(uint16_t tx, uint16_t rx)
{
	w16(FSP(0x6A), tx);
	w16(FSP(0x6B), rx);
	w16(FSP(0x6D), 1);
	if (!wait_bit(FSP(0x6E), 1, 100 * TICKS_1MS))
		return 0;
	print("FSP timed out\r\n");
	return -1;
}

static void fsp_close(void)
{
	w16(FSP(0x6F), 1);
	w16(FSP(0x6A), 0);
	w16(FSP(0x6B), 0);
}

static int send(const uint8_t *from, uint32_t len)
{
	uint32_t n, i;

	fsp_open();
	for (; len; len -= n) {
		n = len < FSP_TX_MAX ? len : FSP_TX_MAX;
		for (i = 0; from && i < n; i++)
			w8(FSP8(i < FSP_TX_LOW_MAX ? FSP_TX + i :
				FSP_TX_HIGH + i - FSP_TX_LOW_MAX), *from++);
		if (fsp_run(n, 0))
			return -1;
		fsp_close();
	}
	return 0;
}

static int receive(uint8_t *to, uint32_t len)
{
	uint32_t n, i;

	fsp_open();
	for (; len; len -= n) {
		n = len < FSP_RX_MAX ? len : FSP_RX_MAX;
		if (fsp_run(0, n))
			return -1;
		for (i = 0; i < n; i++)
			*to++ = r8(FSP8(FSP_RX + i));
		fsp_close();
	}
	return 0;
}

static int command(const uint8_t *cmd, uint32_t len)
{
	int ret;

	cs(0);
	ret = send(cmd, len);
	cs(1);
	return ret;
}

static int command1(uint8_t cmd)
{
	return command(&cmd, 1);
}

static int query(uint8_t cmd, uint8_t *to, uint32_t len)
{
	int ret;

	cs(0);
	ret = send(&cmd, 1);
	if (!ret)
		ret = receive(to, len);
	cs(1);
	return ret;
}

static int wait_ready(void)
{
	uint32_t left = flash.busy_us;
	uint8_t sr;

	for (;;) {
		if (query(CMD_RDSR, &sr, 1))
			return -1;
		if (!(sr & SR_BUSY))
			return 0;
		delay_ticks(BUSY_POLL);
		if (left <= 10) {
			print("NOR stays busy\r\n");
			return -1;
		}
		left -= 10;
	}
}

static int upper_half(int on)
{
	uint8_t cmd[2] = { CMD_WREAR, on };

	return command1(CMD_WREN) || command(cmd, 2) ? -1 : 0;
}

static uint16_t known_read(uint8_t cmd)
{
	switch (cmd) {
	case 0x0B: return 0x01;
	case 0x3B: return 0x02;
	case 0xBB: return 0x03;
	case 0x6B: return 0x0A;
	case 0xEB: return 0x0B;
	}
	return 0;
}

#ifdef SOC_QSPI_HOLD
static void qspi_hold(int on)
{
	if (on) {
		w16(QSPI(0x66), 0);
		rmw16(QSPI(0x67), 0xFF, 0);
	}
	rmw16(QSPI(0x67), 0, 0x4000);
	if (on)
		rmw16(QSPI(0x67), 0x4000, 0);
	rmw16(QSPI(0x67), 0x8000, on ? 0x8000 : 0);
}

static void qspi_idle(void)
{
	uint32_t start = ticks();

	while (r16(QSPI(0x77)) & 0x7C00 && ticks() - start < TICKS_1MS)
		;
}
#endif

static void read_mode(uint8_t cmd, uint8_t dummy)
{
	uint16_t mode = known_read(cmd);

	w16(QSPI(0x7D), dummy ? 0x1000 : 0);
#ifdef SOC_QSPI_HOLD
	rmw16(QSPI(0x70), 0x085F, dummy ? 0x10 | ((dummy - 1) & 0xF) | (dummy > 16) << 6 : 0);
	w16(QSPI(0x72), mode);
	qspi_hold(1);
	qspi_idle();
	qspi_hold(0);
#else
	if (dummy)
		w16(QSPI(0x70), (dummy - 1) | 0x10);
	w16(QSPI(0x72), mode);
#endif
}

static int read_fsp(uint32_t from, uint8_t *to, uint32_t len)
{
	uint8_t at[3] = { from >> 16, from >> 8, from };
	uint8_t dummy = flash.dummy >> 3;
	int ret;

	cs(0);
	ret = send(&flash.read, 1);
	if (flash.read == 0xEB) {
		wires(WIRES_4);
		dummy = flash.dummy >> 1;
	} else if (flash.read == 0xBB) {
		wires(WIRES_2);
		dummy = flash.dummy >> 2;
	}
	if (!ret && !send(at, 3) && !send(0, dummy)) {
		wires(wires_of(flash.read));
		ret = receive(to, len);
	} else {
		ret = -1;
	}
	wires(WIRES_1);
	cs(1);
	return ret;
}

static int bdma_idle(void)
{
	uint32_t start = ticks();

	while (r16(BDMA(0x01)) & BDMA_BUSY)
		if (ticks() - start > 100 * TICKS_1MS) {
			print("BDMA stays busy\r\n");
			return -1;
		}
	return 0;
}

static uint32_t bdma_target(uint32_t a)
{
	if (a >> 28 == IMI_BASE >> 28) {
		w16(BDMA(0x03), BDMA_IMI);
		return a & 0x0FFFFFFF;
	}
	w16(BDMA(0x03), 0);
	return a - DRAM_BASE;
}

static int bdma_run(uint32_t len)
{
	w16(BDMA(0x08), len);
	w16(BDMA(0x09), len >> 16);
	w16(BDMA(0x00), 1);
	if (!wait_bit(BDMA(0x01), BDMA_IS_DONE, ((len >> 10) + 10) * TICKS_1MS))
		return 0;
	print("BDMA timed out\r\n");
	return -1;
}

static int read_bdma(uint32_t from, uint32_t to, uint32_t len)
{
	int ret;

	cs(0);
	read_mode(flash.read, flash.dummy);
	ret = bdma_idle();
	if (!ret) {
		w16(BDMA(0x01), BDMA_CLEAR);
		w16(BDMA(0x00), 0);
		w16(BDMA(0x02), BDMA_FROM_SPI);
		to = bdma_target(to);
		w16(BDMA(0x04), from);
		w16(BDMA(0x05), from >> 16);
		w16(BDMA(0x1A), 0);
		w16(BDMA(0x06), to);
		w16(BDMA(0x07), to >> 16);
		w16(BDMA(0x1B), 0);
		ret = bdma_run(len);
	}
	read_mode(CMD_FAST_READ, 8);
	cs(1);
	return ret;
}

int nor_read(uint32_t from, uint32_t to, uint32_t len)
{
	uint32_t at, n;
	int ret;

	for (; len; from += n, to += n, len -= n) {
		if (upper_half(from >= MIB16))
			return -1;
		at = from & (MIB16 - 1);
		n = len < MIB16 - at ? len : MIB16 - at;
		if (flash.no_dma || n < DMA_MIN || to & (DMA_ALIGN - 1))
			ret = read_fsp(at, (uint8_t *)to, n);
		else
			ret = read_bdma(at, to, n);
		if (ret)
			return -1;
	}
	return 0;
}

static void controller_init(void)
{
	soc_nor_setup();
	rmw16(QSPI(0x67), 0x4000, 0x4000);
	rmw16(QSPI(0x67), 0x8000, 0);
	rmw8(QSPI(0x0A), 0, CS_SOFT);
	cs(1);
	read_mode(CMD_FAST_READ, 8);
}

static int chip_reset(void)
{
	return command1(CMD_RESET_ON) || command1(CMD_RESET) || wait_ready() ? -1 : 0;
}

static void sr_change(const struct sr_field *f, int set)
{
	static const uint8_t cmds[] = { CMD_RDSR, CMD_RDSR2, CMD_RDSR3 };
	uint32_t old = 0, v, which = f->which;
	unsigned int i, n = 0;
	uint8_t b, cmd[4];

#ifdef SOC_NOR_NRI
	if (!which)
		which = f->cmd == 0x31 ? 2 : f->cmd == 0x11 ? 4 : 1;
#endif
	for (i = 0; i < sizeof(cmds) && n < f->len; i++) {
		if (!(which >> i & 1))
			continue;
		if (query(cmds[i], &b, 1))
			return;
		old |= (uint32_t)b << (n++ << 3);
	}
	v = set ? old | f->value : old & ~(uint32_t)f->value;
	if (!n) {
		if (query(CMD_RDSR, &b, 1))
			return;
		old = b & ~(SR_BUSY | SR_WEL);
	}
	if (v == old || f->len > 2)
		return;
	cmd[0] = f->cmd;
	cmd[1] = v;
	cmd[2] = v >> 8;
	if (command1(CMD_WREN) || command(cmd, 1 + f->len) || wait_ready())
		print("NOR status write failed\r\n");
}

static void unlock(const struct flash_entry *e)
{
	if (e->clear.blocks.len)
		sr_change(&e->clear.blocks, 0);
	if (e->clear.complement.len)
		sr_change(&e->clear.complement, 0);
}

static void show_protection(const struct flash_entry *e)
{
	static const char *const names[] = { "CMP ", "TB ", "BP ", "SRP0 ", "SRP1 " };
	const struct sr_field *f = &e->now.complement;
	unsigned int i;
	uint8_t v[4];

	for (i = 0; i < 5; i++, f++) {
		if (!f->len || f->len > 2)
			continue;
		v[1] = 0;
		if (query(f->cmd, v, f->len))
			continue;
		print(names[i]);
		print_hex((v[0] | v[1] << 8) & f->value, 4);
		print("\r\n");
	}
}

static uint32_t crc(uint32_t from, uint32_t len)
{
	return xz_crc32((const uint8_t *)from, len, 0);
}

static int is_entry(void)
{
	return !memcmp((const void *)TABLE_ENTRY, table_magic, sizeof(table_magic) - 1);
}

static int is_ours(const struct flash_entry *e, const uint8_t *id)
{
	return e->id_len && e->id_len <= sizeof(e->id) && !memcmp(e->id, id, e->id_len);
}

#ifndef SOC_NOR_NRI
static int extra_ok(uint32_t at, const struct flash_entry *e)
{
	uint32_t len = EXTRA_SIZE * e->extra, to = TABLE_ENTRY + ENTRY_SIZE;

	if (!e->extra)
		return 1;
	if (len > TABLE_STEP || nor_read(at + ENTRY_SIZE, to, len))
		return 0;
	return *(uint32_t *)to == crc(to + 4, len - 4);
}
#endif

#if CFG_FLASH_TABLE_UPDATE
static int erase(const struct flash_entry *e, uint32_t at, uint32_t len)
{
	uint32_t n;

	if (!len || (at | len) & (len - 1) || at > e->size)
		return -1;
	for (; len; at += n, len -= n) {
		uint8_t cmd[4] = { CMD_ERASE_4K, at >> 16, at >> 8, at };

		n = e->sector;
		if (!(len & (e->block - 1))) {
			cmd[0] = CMD_ERASE_64K;
			n = e->block;
		}
		if (upper_half(at >= MIB16) || command1(CMD_WREN) ||
		    command(cmd, 4) || wait_ready())
			return -1;
	}
	return 0;
}

static int push_bdma(uint32_t from, uint32_t len)
{
	int ret;

	fsp_open();
	w16(FSP(0x79), FSP_DMA_ON);
	w16(FSP(0x78), (len < FSP_DMA_MAX ? len : FSP_DMA_MAX) + 1);
	w16(FSP(0x6A), 0);
	w16(FSP(0x6B), 0);
	w16(FSP(0x6D), 1);
	miu_flush();
	ret = bdma_idle();
	if (!ret) {
		w16(BDMA(0x01), BDMA_CLEAR);
		w16(BDMA(0x00), 0);
		w16(BDMA(0x02), BDMA_TO_FSP);
		from = bdma_target(from);
		w16(BDMA(0x04), from);
		w16(BDMA(0x05), from >> 16);
		w16(BDMA(0x06), 0);
		w16(BDMA(0x07), 0);
		ret = bdma_run(len);
	}
	if (!ret)
		ret = wait_bit(FSP(0x6E), 1, 100 * TICKS_1MS);
	fsp_close();
	w16(FSP(0x79), 0);
	w16(FSP(0x78), 0);
	return ret;
}

static int push(uint32_t from, uint32_t len)
{
	uint32_t n;
	int ret = 0;

	for (; len && !ret; from += n, len -= n) {
		n = len;
		if (from & (DMA_ALIGN - 1)) {
			n = DMA_ALIGN - (from & (DMA_ALIGN - 1));
			n = n < len ? n : len;
		}
		ret = n < DMA_MIN || flash.no_dma ? send((const uint8_t *)from, n) :
						    push_bdma(from, n);
	}
	return ret;
}

static int program(const struct flash_entry *e, uint32_t at, uint32_t from, uint32_t len)
{
	uint32_t n;
	int ret;

	for (; len; at += n, from += n, len -= n) {
		uint8_t where[3] = { at >> 16, at >> 8, at };

		n = e->page - (at & (e->page - 1));
		n = n < len ? n : len;
		if (upper_half(at >= MIB16) || command1(CMD_WREN))
			return -1;
		cs(0);
		ret = send(&flash.program, 1);
		if (flash.program == 0x38)
			wires(WIRES_4);
		if (!ret)
			ret = send(where, 3);
		wires(wires_of(flash.program));
		if (!ret)
			ret = push(from, n);
		wires(WIRES_1);
		cs(1);
		if (ret || wait_ready())
			return -1;
	}
	return 0;
}

#ifdef SOC_NOR_NRI
static void store(uint32_t at, uint32_t from)
{
	const struct flash_entry *e = (const struct flash_entry *)TABLE_ENTRY;
	uint32_t to = TABLE_ENTRY + ENTRY_STEP;

	if (nor_read(from, to, ENTRY_STEP) ||
	    nor_read(at + ENTRY_STEP, to + ENTRY_STEP, TABLE_STEP - ENTRY_STEP))
		return;
	unlock(e);
	if (erase(e, at, e->sector) || program(e, at, to, TABLE_STEP))
		print(", table update failed");
	else
		print(", table updated");
}
#else
static void store(uint32_t at, uint32_t from)
{
	struct flash_entry *e = (struct flash_entry *)TABLE_ENTRY;
	uint32_t len = ENTRY_SIZE, i, to = TABLE_ENTRY + ENTRY_SIZE;

	for (i = 0; i < e->extra && len + EXTRA_SIZE <= e->sector; i++) {
		if (nor_read(from + ENTRY_SIZE * (i + 1), to, ENTRY_SIZE))
			return;
		memmove((void *)to, (const void *)(to + 32), EXTRA_SIZE);
		to += EXTRA_SIZE;
		len += EXTRA_SIZE;
	}
	if (e->extra)
		*(uint32_t *)(TABLE_ENTRY + ENTRY_SIZE) =
			crc(TABLE_ENTRY + ENTRY_SIZE + 4, len - ENTRY_SIZE - 4);
	e->crc = crc(TABLE_ENTRY, ENTRY_CRC_LEN);
	unlock(e);
	if (erase(e, at, e->sector) || program(e, at, TABLE_ENTRY, len))
		print(", table update failed");
	else
		print(", table updated");
}
#endif
#endif

#ifdef SOC_NOR_NRI
static const struct flash_entry *entry_read(uint32_t at, const uint8_t *id)
{
	const struct flash_entry *e = (const struct flash_entry *)TABLE_ENTRY;

	if (nor_read(at + ENTRY_AT, TABLE_ENTRY, ENTRY_SIZE) || !is_entry() ||
	    e->crc != crc(TABLE_ENTRY + 8, ENTRY_SIZE - 8))
		return 0;
	return is_ours(e, id) ? e : 0;
}

static const struct flash_entry *table_find(uint8_t *id)
{
	const struct flash_entry *e = (const struct flash_entry *)TABLE_ENTRY;
	uint32_t at = 0, list, i, slot = 0;

	if (nor_read(TABLE_POINTER, (uint32_t)&at, 2))
		return 0;
	for (at = (at + TABLE_NEW - 1) & ~(TABLE_NEW - 1);; at += TABLE_STEP) {
		if (at >= TABLE_END || nor_read(at, TABLE_ENTRY, 16))
			return 0;
		if (!memcmp(e, parts_magic, 16))
			break;
		if (nor_read(at + ENTRY_AT, TABLE_ENTRY, ENTRY_SIZE) || !is_entry())
			continue;
		slot = at;
		if (entry_read(at, id))
			return e;
	}
	list = at + TABLE_NEW;
	for (i = 0; i < ENTRY_MAX; i++, list += ENTRY_STEP) {
		if (entry_read(list, id)) {
			print(" in the chip list");
#if CFG_FLASH_TABLE_UPDATE
			if (slot)
				store(slot, list);
#endif
			return e;
		}
		if (!is_entry())
			break;
	}
	(void)slot;
	return 0;
}
#else
static const struct flash_entry *table_find(uint8_t *id)
{
	const struct flash_entry *e = (const struct flash_entry *)TABLE_ENTRY;
	uint32_t at = 0, slot;

	if (nor_read(TABLE_POINTER, (uint32_t)&at, 2))
		return 0;
	for (at = (at + TABLE_STEP - 1) & ~(TABLE_STEP - 1); at < TABLE_END; at += TABLE_STEP)
		if (nor_read(at, TABLE_ENTRY, 16) || is_entry())
			break;
	if (!is_entry())
		at = TABLE_DEFAULT;
	if (nor_read(at, TABLE_ENTRY, ENTRY_SIZE))
		return 0;
	if (is_entry() && e->crc == crc(TABLE_ENTRY, ENTRY_CRC_LEN) && is_ours(e, id) &&
	    extra_ok(at, e))
		return e;

	if (nor_read(at + ENTRY_SIZE, TABLE_ENTRY, 16))
		return 0;
	slot = is_entry() ? at - TABLE_NEW : at;
	for (at = slot + TABLE_NEW;; at += ENTRY_SIZE) {
		if (nor_read(at, TABLE_ENTRY, ENTRY_SIZE) || !is_entry())
			return 0;
		if (is_ours(e, id))
			break;
	}
	print(" in the chip list");
#if CFG_FLASH_TABLE_UPDATE
	store(slot, at);
#endif
	return e;
}
#endif

static void table_apply(const struct flash_entry *e)
{
#ifdef SOC_NOR_NRI
	unlock(e);
#endif
	if (e->has_quad)
		sr_change(&e->quad_on, 1);
#ifndef SOC_NOR_NRI
	unlock(e);
#endif
	soc_nor_clock(e->mhz);
	if (known_read(e->read.cmd)) {
		flash.read = e->read.cmd;
		flash.dummy = e->read.dummy;
	}
	flash.program = e->program.cmd;
	flash.busy_us = e->busy_us;
	flash.no_dma = e->flags[0] & 1;
	if (CFG_FLASH_STATUS)
		show_protection(e);
}

static int8_t ready;

int nor_init(void)
{
	const struct flash_entry *e = 0;
	uint8_t id[16];

	if (ready)
		return ready < 0 ? -1 : 0;
	ready = -1;

	xz_crc32_init();
	controller_init();
	if (chip_reset() || query(CMD_RDID, id, sizeof(id)))
		return -1;
	print("NOR ");
	print_hex(id[0] << 16 | id[1] << 8 | id[2], 6);
	if (!id[0] || id[0] == 0xFF) {
		print("\r\n");
		return -1;
	}
	if (CFG_FLASH_TABLE)
		e = table_find(id);
	if (e) {
		table_apply(e);
	} else {
		soc_nor_clock(54);
		flash.no_dma = 0;
	}
	print(e ? ", read " : ", not in the table, read ");
	print_hex(flash.read, 2);
	print("\r\n");
	ready = 1;
	return 0;
}

static int nor_find(struct extent *e, int copy)
{
#if CFG_PARTS
	return parts_cis_find(nor_read, e, copy);
#else
	(void)e;
	return copy < 0 ? 1 : -1;
#endif
}

static int nor_extent_read(const struct extent *e, uint32_t from, uint32_t to, uint32_t len)
{
	if (from + len > e->size)
		return -1;
	return nor_read(e->at + from, to, len);
}

const struct store nor_store = {
	.name = "NOR",
	.init = nor_init,
	.find = nor_find,
	.read = nor_extent_read,
	.uboot_at = SOC_NOR_UBOOT,
	.cust_at = SOC_NOR_CUST,
};

#if CFG_AB_SLOTS
#if !CFG_FLASH_TABLE || !CFG_FLASH_TABLE_UPDATE
#error "AB_SLOTS writes flash: it needs FLASH_TABLE and FLASH_TABLE_UPDATE"
#endif

int nor_write(uint32_t at, uint32_t from, uint32_t len)
{
	const struct flash_entry *e = (const struct flash_entry *)TABLE_ENTRY;

	if (!is_entry())
		return -1;
	unlock(e);
	return erase(e, at, len < e->sector ? e->sector : len) || program(e, at, from, len) ? -1 : 0;
}
#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "load.h"
#include "../../xz/xz_config.h"

#define WINDOW		0x14000000u
#define UIMAGE_MAGIC	0x56190527

#ifdef SOC_NOR_SETUP
int SOC_NOR_SETUP(void);
#endif

#ifndef SOC_NOR_OWN_READ

#define WINDOW_SIZE	0x1000000u
#define BDMA(n)		REG(BDMA0, n)
#define BDMA_FROM_SPI	0x4035
#define BDMA_BUSY	0x0002
#define BDMA_IS_DONE	0x0008
#define BDMA_CLEAR	0x001C
#define BUSY_LIMIT	(5000 * TICKS_1MS)
#define DMA_MIN		64
#define DMA_ALIGN	16
#define DMA_REACH	0x40000000u

#ifndef SOC_NOR_DMA_FROM
#define SOC_NOR_DMA_FROM	WINDOW
#endif
#ifdef SOC_NOR_HAS_DMA
int SOC_NOR_HAS_DMA(void);
#else
#define SOC_NOR_HAS_DMA()	1
#endif

static void copy(uint32_t from, uint32_t to, uint32_t len)
{
	for (; len >= 4 && !((from | to) & 3); from += 4, to += 4, len -= 4)
		*(volatile uint32_t *)to = *(volatile uint32_t *)(WINDOW + from);
	while (len--)
		w8(to++, r8(WINDOW + from++));
}

static int read_bdma(uint32_t from, uint32_t to, uint32_t len)
{
	uint32_t start = ticks();

	while (r16(BDMA(0x01)) & BDMA_BUSY)
		if (ticks() - start > BUSY_LIMIT) {
			print("BDMA stays busy\r\n");
			return -1;
		}
	from += SOC_NOR_DMA_FROM;
	to -= DRAM_BASE;
	w16(BDMA(0x01), BDMA_CLEAR);
	w16(BDMA(0x02), BDMA_FROM_SPI);
	w16(BDMA(0x03), 0);
	w16(BDMA(0x04), from);
	w16(BDMA(0x05), from >> 16);
	w16(BDMA(0x06), to);
	w16(BDMA(0x07), to >> 16);
	w16(BDMA(0x08), len);
	w16(BDMA(0x09), len >> 16);
	w16(BDMA(0x00), 1);
	if (wait_bit(BDMA(0x01), BDMA_IS_DONE, ((len >> 10) + 10) * TICKS_1MS)) {
		print("BDMA timed out\r\n");
		return -1;
	}
#ifdef SOC_NOR_DMA_ACK
	rmw16(BDMA(0x01), 0, BDMA_IS_DONE);
#endif
	return 0;
}

int nor_read(uint32_t from, uint32_t to, uint32_t len)
{
	uint32_t n = 0;

	if (from > WINDOW_SIZE || len > WINDOW_SIZE - from)
		return -1;
	if (len >= DMA_MIN && !((from | to) & (DMA_ALIGN - 1)) && to >= DRAM_BASE &&
	    to - DRAM_BASE < DMA_REACH && SOC_NOR_HAS_DMA()) {
		n = len & ~(DMA_ALIGN - 1);
		if (read_bdma(from, to, n))
			return -1;
		miu_flush();
	}
	copy(from + n, to + n, len - n);
	return 0;
}

#endif

int nor_init(void)
{
	static int8_t ready;

	if (ready)
		return ready < 0 ? -1 : 0;
	xz_crc32_init();
	ready = 1;
#ifdef SOC_NOR_SETUP
	if (SOC_NOR_SETUP())
		ready = -1;
#endif
	return ready < 0 ? -1 : 0;
}

#if defined(SOC_NOR_UBOOT2) && !defined(SOC_MXP_BACKUP)
static int is_uimage(uint32_t at)
{
	uint32_t magic;

	return !nor_read(at, (uint32_t)&magic, 4) && magic == UIMAGE_MAGIC;
}
#endif

static int nor_find(struct extent *e, int copy)
{
	int ret = copy < 0 ? 1 : -1;

#if CFG_PARTS
	ret = parts_mxp_find(nor_read, e, copy);
#endif
#if defined(SOC_NOR_UBOOT2) && !defined(SOC_MXP_BACKUP)
	if (ret > 0 && !CFG_CHAIN_CUST && !is_uimage(e->at) && is_uimage(SOC_NOR_UBOOT2))
		e->at = SOC_NOR_UBOOT2;
#endif
	(void)e;
	return ret;
}

static int nor_extent_read(const struct extent *e, uint32_t from, uint32_t to, uint32_t len)
{
	if (from > e->size || len > e->size - from)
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

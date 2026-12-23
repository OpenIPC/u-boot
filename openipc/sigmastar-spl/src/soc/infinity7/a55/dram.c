/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "a55.h"

#define BDMA(n)		REG(BDMA0, n)
#define BDMA_DONE	8

#define BIST(n)		REG(0x1668, n)
#define BIST_DONE	4

#define COPIES		(DRAM_BASE + 0x800)

void bdma_run(const struct bdma *b)
{
	unsigned int i;

	if (SOC_BDMA_CLEARS) {
		w16(BDMA(0x03), 0);
		for (i = 0x0A; i <= 0x10; i++)
			w16(BDMA(i), 0);
		w16(BDMA(0x1A), 0);
		w16(BDMA(0x1B), 0);
	}
	w16(BDMA(0x01), 0x1C);
	w16(BDMA(0x02), b->mode);
	w16(BDMA(0x03), 0);
	w16(BDMA(0x04), b->src);
	w16(BDMA(0x05), b->src >> 16);
	w16(BDMA(0x1A), b->src_hi);
	w16(BDMA(0x06), b->dst);
	w16(BDMA(0x07), b->dst >> 16);
	w16(BDMA(0x1B), b->dst_hi);
	w16(BDMA(0x08), b->len);
	w16(BDMA(0x09), b->len >> 16);
	if (b->mode == BDMA_FILL) {
		w16(BDMA(0x0A), b->fill);
		w16(BDMA(0x0B), b->fill >> 16);
	}
	w16(BDMA(0x00), 1);
	while (!(r16(BDMA(0x01)) & BDMA_DONE))
		;
}

static uint32_t tag(unsigned int code)
{
	return *(volatile uint32_t *)(DRAM_BASE + (code ? 0x100000u << code : 0));
}

/* log2 of the size in MiB, 5 to 16, or 0 */
unsigned int dram_code(void)
{
	static const uint8_t tags[] = { 1, 3, 2, 4, 5, 6, 7, 8, 9, 0xA, 0xB, 0xC };
	struct bdma b = { .mode = BDMA_FILL, .len = 16 };
	unsigned int i, code;

	for (i = 0; i < ARRAY_SIZE(tags); i++) {
		b.dst = i && i < 8 ? 0x1000000u << i : 0;
		b.dst_hi = i < 8 ? 0 : 1 << (i - 8);
		b.fill = tags[i] * 0x11111111u;
		bdma_run(&b);
	}
	b.mode = BDMA_COPY;
	b.dst_hi = 0;
	for (i = 0; i < 4; i++) {
		b.src = i ? 0 : 0x80000000u;
		b.src_hi = i ? 1 << (i - 1) : 0;
		b.dst = COPIES - DRAM_BASE + 0x100 * i;
		bdma_run(&b);
	}
	if (tag(0) == 0x11111111)
		return 16;
	for (i = 4; i--;)
		if (*(volatile uint32_t *)(COPIES + 0x100 * i) == tags[7 + i] * 0x11111111u)
			return 12 + i;
	for (code = 11; code > 5; code--)
		if (tag(code - 1) == tags[code - 5] * 0x11111111u)
			return code;
	return tag(0) == tags[11] * 0x11111111u ? 5 : 0;
}

int dram_bist(uint32_t end)
{
	uint16_t v;

	rmw16(REG(0x1650, 0x59), 0, 0xC000);
	w16(BIST(0x50), 0);
	rmw16(BIST(0x52), 0, 0x18);
	w16(BIST(0x57), 0);
	w16(BIST(0x58), 0);
	w16(BIST(0x54), end);
	w16(BIST(0x55), end >> 16);
	w16(BIST(0x56), 0x5AA5);
	w16(BIST(0x50), 0x0F03);
	do
		v = r16(BIST(0x59));
	while (!(v & BIST_DONE));
	if ((v & 7) != BIST_DONE)
		return -1;
	w16(BIST(0x50), 0);
	rmw16(REG(0x1650, 0x59), 0xC000, 0);
	return 0;
}

void count_start(uint8_t source, uint8_t channel)
{
	w8(REG(CHIPTOP, 0x77), source);
	w8(REG(CHIPTOP, 0x75), channel);
	w8(REG(CHIPTOP, 0x75) + 1, 0x40);
	w8(REG(CHIPTOP, 0x76), 1);
	w8(REG(CHIPTOP, 0x70) + 1, 0x80);
}

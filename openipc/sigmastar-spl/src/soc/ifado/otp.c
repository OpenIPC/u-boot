/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"

#if CFG_EFUSE_SERVICE

#define OTP(n)		REG(0x0021, n)

#define CACHE_LINE	64u

#define OP_WRITE	1
#define OP_READ		2

#define ERR_FIELD	0xFF01
#define ERR_LENGTH	0xFF02
#define ERR_OP		0xFF03
#define ERR_VALUE	0xFF04

struct field {
	uint8_t id, lo;
	uint16_t reg, hi;
};

static const struct field fields[] = {
	{ 0x00, 0, 0xFD, 0x7FF }, { 0x01, 0, 0xF9, 0x1F },
	{ 0x02, 0, 0x4D, 7 },
	{ 0x03, 3, 0x72, 3 }, { 0x04, 4, 0x72, 4 },
	{ 0x05, 0, 0xB5, 0x7F }, { 0x06, 0, 0xC6, 0x7F },
	{ 0x07, 0, 0xD7, 0x7F }, { 0x08, 0, 0xE8, 0x7F },
	{ 0x0D, 0, 0x73, 0 }, { 0x0E, 1, 0x73, 1 },
	{ 0x0F, 2, 0x73, 2 }, { 0x10, 3, 0x73, 3 },
	{ 0x11, 4, 0x73, 4 }, { 0x12, 5, 0x73, 5 },
	{ 0x13, 6, 0x73, 6 }, { 0x14, 7, 0x73, 7 },
	{ 0x1D, 0, 0xA7, 0x1F }, { 0x1E, 1, 0x72, 1 },
	{ 0x1F, 6, 0x4C, 6 }, { 0x20, 5, 0x4C, 5 },
	{ 0x21, 0, 0xAC, 0x3F }, { 0x22, 6, 0x72, 6 },
	{ 0x23, 7, 0x72, 7 }, { 0x24, 4, 0x74, 7 },
	{ 0x25, 3, 0x74, 3 }, { 0x26, 0, 0x1F, 0x3F },
	{ 0x27, 0, 0x95, 0x3F }, { 0x28, 0, 0x72, 0 },
	{ 0x29, 0, 0x9E, 0x3F }, { 0x2A, 2, 0x72, 2 },
	{ 0x2B, 0, 0x75, 0x3F }, { 0x2C, 0, 0x7D, 0xBF },
};

static uint32_t timer(void)
{
	uint32_t lo, hi;

	asm volatile("isb; mrrc p15, 0, %0, %1, c14" : "=r" (lo), "=r" (hi));
	return lo;
}

static void wait_us(uint32_t us)
{
	uint32_t start = timer();

	while (timer() - start < us * SOC_ARCH_TIMER)
		;
}

static uint8_t otp_read(uint16_t reg)
{
	w16(OTP(0x02), reg);
	wait_us(2);
	w16(OTP(0x00), 0x950B);
	wait_us(2);
	w16(OTP(0x01), 0x8001);
	wait_us(5);
	wait_us(10);
	return r16(OTP(0x32));
}

static void otp_write(uint16_t reg, uint8_t v)
{
	w16(OTP(0x06), 0xFF02);
	wait_us(2);
	w16(OTP(0x00), 0x9506);
	wait_us(1000);
	w16(OTP(0x03), reg);
	wait_us(1000);
	w16(OTP(0x04), v);
	wait_us(1000);
	w16(OTP(0x01), 0x8001);
	wait_us(500);
	wait_us(250);
	wait_us(250);
}

static uint16_t serve(uint32_t out, uint32_t op, const struct field *f, uint32_t at, uint32_t v)
{
	uint32_t bits = f->hi + 1 - f->lo, i, n = 0;
	uint8_t mask = bits < 8 ? (1u << (f->hi + 1)) - (1u << f->lo) : 0xFF;

	if (!(op & (OP_WRITE | OP_READ)))
		return ERR_OP;
	if (op == OP_WRITE) {
		while (++n < 4 && v >> (n << 3))
			;
		if (bits < 8) {
			if (n > 1)
				return ERR_VALUE;
			otp_write(f->reg, v & mask);
			return 0;
		}
		if (bits < (n + at) << 3)
			return ERR_LENGTH;
		if (bits >= 32)
			n = 4;
		for (i = 0; i < n; i++)
			otp_write(f->reg + at + i, v >> (i << 3));
	} else if (op == OP_READ) {
		w16(out + 2, bits < 8 ? 1 : bits >> 3);
		if (bits < 8)
			w8(out + 4, otp_read(f->reg) & mask);
		else
			for (i = 0; i < bits >> 3; i++)
				w8(out + 4 + i, otp_read(f->reg + i));
	}
	return 0;
}

static void cache_clean(uint32_t from, uint32_t len)
{
	uint32_t a;

	for (a = from & ~(CACHE_LINE - 1); a < from + len; a += CACHE_LINE)
		asm volatile("mcr p15, 0, %0, c7, c10, 1" : : "r" (a));
	asm volatile("dsb");
}

/* runs in monitor mode at 0x20000400, away from the rest of the image */
uint32_t otp_call(uint32_t out, uint32_t op, uint32_t where, uint32_t v)
{
	uint16_t status = ERR_FIELD;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(fields); i++)
		if (fields[i].id == where >> 24)
			status = serve(out, op, &fields[i], where & 0xFFFFFF, v);
	w16(out, status);
	cache_clean(out, op == OP_READ && !status ? 0x440 : 0x40);
	return 0;
}

#endif

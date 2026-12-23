/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"

#if CFG_EFUSE_SERVICE

#define OTP(n)		REG(0x1018, n)
#define KEY_BITS	REG(CORNER, 0x70)
#define KEY_4096	0x8000
#define KEY_USED	0x0010
#define KEY_USED_4096	0x1000000u

#define CACHE_LINE	64u
#define CLEAN_ANSWER	0x440
#define CLEAN_STATUS	0x40

#define OP_WRITE	1
#define OP_READ		2

#define ERR_FIELD	0xFF01
#define ERR_LENGTH	0xFF02
#define ERR_OP		0xFF03

#define READ_ONLY	0x8000
#define KEY_FIELD	0

/* in 32-bit fuse words, the size in bytes */
static const struct field {
	uint8_t id;
	uint16_t word, size;
} fields[] = {
	{ KEY_FIELD, 0x18A, 512 },
	{ 0x01, 0x189, 4 }, { 0x02, 0x079, 4 }, { 0x03, 0x080, 4 }, { 0x04, 0x081, 4 },
	{ 0x05, 0x161, 16 }, { 0x06, 0x166, 16 }, { 0x07, 0x16B, 16 }, { 0x08, 0x170, 16 },
	{ 0x09, 0x175, 16 }, { 0x0A, 0x17A, 16 }, { 0x0B, 0x17F, 16 }, { 0x0C, 0x184, 16 },
	{ 0x0D, 0x082, 4 }, { 0x0E, 0x083, 4 }, { 0x0F, 0x084, 4 }, { 0x10, 0x085, 4 },
	{ 0x11, 0x086, 4 }, { 0x12, 0x087, 4 }, { 0x13, 0x088, 4 }, { 0x14, 0x089, 4 },
	{ 0x15, 0x08A, 4 }, { 0x16, 0x08B, 4 }, { 0x17, 0x08C, 4 }, { 0x18, 0x08D, 4 },
	{ 0x19, 0x08E, 4 }, { 0x1A, 0x08F, 4 }, { 0x1B, 0x090, 4 }, { 0x1C, 0x091, 4 },
	{ 0x1D, 0x15C, 4 }, { 0x1E, 0x07D, 4 }, { 0x1F, 0x07B, 4 }, { 0x20, 0x07A, 4 },
	{ 0x21, 0x15E, 8 }, { 0x22, 0x092, 4 }, { 0x23, 0x093, 4 }, { 0x24, 0x095, 4 },
	{ 0x25, 0x094, 4 }, { 0x26, READ_ONLY | 0x04F, 8 }, { 0x27, READ_ONLY | 0x156, 8 },
	{ 0x28, READ_ONLY | 0x07C, 4 }, { 0x29, READ_ONLY | 0x159, 8 },
	{ 0x2A, READ_ONLY | 0x07E, 4 }, { 0x2D, 0x013, 8 }, { 0x2B, 0x096, 256 },
	{ 0x2C, 0x0D6, 512 }, { 0x2E, READ_ONLY | 0x052, 8 }, { 0x2F, 0x010, 4 },
	{ 0x30, 0x015, 4 }, { 0x31, 0x016, 4 }, { 0x32, 0x017, 4 }, { 0x33, 0x018, 4 },
	{ 0x34, 0x019, 8 }, { 0x35, 0x01B, 4 }, { 0x36, 0x160, 4 }, { 0x37, 0x165, 4 },
	{ 0x38, 0x16A, 4 }, { 0x39, 0x16F, 4 }, { 0x3A, 0x174, 4 }, { 0x3B, 0x179, 4 },
	{ 0x3C, 0x17E, 4 }, { 0x3D, 0x183, 4 }, { 0x3E, 0x188, 4 }, { 0x3F, 0x20B, 4 },
	{ 0x40, 0x01D, 4 }, { 0xA0, 0x300, 1024 }, { 0xA1, 0x2F8, 4 }, { 0xA2, 0x2F9, 4 },
	{ 0xA3, 0x2FA, 4 }, { 0xA4, 0x2FB, 4 }, { 0xA5, 0x2FC, 4 }, { 0xA6, 0x2FD, 4 },
	{ 0xA7, 0x2FE, 4 }, { 0xA8, 0x2FF, 4 },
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

static uint32_t otp_read(uint16_t word)
{
	w16(OTP(0x02), word);
	wait_us(2);
	w16(OTP(0x00), 0x950B);
	wait_us(2);
	w16(OTP(0x01), 0x8001);
	wait_us(5);
	wait_us(10);
	return (uint32_t)r16(OTP(0x33)) << 16 | r16(OTP(0x32));
}

static void otp_write(uint16_t word, uint32_t v)
{
	w16(OTP(0x06), 2);
	wait_us(2);
	w16(OTP(0x00), 0x9506);
	wait_us(1000);
	w16(OTP(0x03), word);
	wait_us(1000);
	w16(OTP(0x04), v);
	wait_us(1000);
	w16(OTP(0x05), v >> 16);
	wait_us(1000);
	w16(OTP(0x01), 0x8001);
	wait_us(500);
	wait_us(250);
	wait_us(250);
}

static uint16_t serve(uint32_t out, uint32_t op, const struct field *f, uint32_t at, uint32_t v)
{
	uint32_t word = f->word & ~READ_ONLY, size = f->size, i, k;

	if (!(op & (f->word & READ_ONLY ? OP_READ : OP_READ | OP_WRITE)))
		return ERR_OP;
	if (op == OP_WRITE) {
		if (at >= size)
			return ERR_LENGTH;
		otp_write(word + (at >> 2), v);
	} else if (op == OP_READ) {
		if (f->id == KEY_FIELD && otp_read(KEY_USED) < KEY_USED_4096 &&
		    !(r16(KEY_BITS) & KEY_4096))
			size = 256;
		w16(out + 2, size);
		for (i = 0; i < size; i += 4) {
			v = otp_read(word + (i >> 2));
			for (k = 0; k < 4; k++)
				w8(out + 4 + i + k, v >> 8 * k);
		}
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

	for (i = 0; i < ARRAY_SIZE(fields) && status == ERR_FIELD; i++)
		if (fields[i].id == where >> 24)
			status = serve(out, op, &fields[i], where & 0xFFFFFF, v);
	w16(out, status);
	cache_clean(out, status ? CLEAN_STATUS : CLEAN_ANSWER);
	return 0;
}

#endif

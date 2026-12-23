/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"

#if CFG_EFUSE_SERVICE

#define OTP(n)		REG(0x1018, n)
#define RESULT		0xA0010000u

#define OP_WRITE	1
#define OP_READ		2

#define ERR_FIELD	0xFF01
#define ERR_LENGTH	0xFF02
#define ERR_OP		0xFF03

static const struct field {
	uint8_t id, reg;
	uint16_t len;
} fields[] = {
	{ 0x00, 0xBF, 0x100 }, { 0x01, 0xFF, 4 }, { 0x02, 0x8D, 4 },
	{ 0x03, 0x94, 4 }, { 0x04, 0x95, 4 }, { 0x05, 0xAB, 0x10 },
	{ 0x06, 0xB0, 0x10 }, { 0x07, 0xB5, 0x10 }, { 0x08, 0xBA, 0x10 },
	{ 0x09, 0x96, 4 }, { 0x0A, 0x97, 4 }, { 0x0B, 0x98, 4 },
	{ 0x0C, 0x99, 4 }, { 0x0D, 0x9A, 4 }, { 0x0E, 0x9B, 4 },
	{ 0x0F, 0x9C, 4 }, { 0x10, 0x9D, 4 }, { 0x18, 0x39, 8 },
	{ 0x19, 0x8E, 8 }, { 0x1A, 0xA8, 8 },
};

static void put(unsigned int n, uint16_t v, uint32_t settle)
{
	w16(OTP(n), v);
	delay_ticks(settle);
}

static uint32_t otp_read(uint8_t reg)
{
	put(0x02, reg, 24);
	put(0x00, 0x0B, 24);
	put(0x01, 0x8000, 24);
	put(0x01, 0x8001, 24);
	put(0x01, 0x8000, 60);
	return r16(OTP(0x32)) | (uint32_t)r16(OTP(0x33)) << 16;
}

static void otp_write(uint8_t reg, uint32_t v)
{
	put(0x51, 3, 24);
	put(0x06, 3, 24);
	put(0x00, 6, TICKS_1MS);
	put(0x03, reg, TICKS_1MS);
	put(0x04, v, TICKS_1MS);
	put(0x05, v >> 16, TICKS_1MS);
	put(0x01, 0x8000, TICKS_1MS);
	put(0x01, 0x8001, TICKS_1MS);
	put(0x01, 0x8000, TICKS_1MS);
}

static uint16_t serve(uint32_t op, const struct field *f, uint32_t at, uint32_t v)
{
	volatile uint32_t *out = (volatile uint32_t *)(RESULT + 4);
	uint32_t i;

	if (op == OP_WRITE) {
		if (at >= f->len || at & 3)
			return ERR_LENGTH;
		otp_write(f->reg + (at >> 2), v);
		return 0;
	}
	if (op != OP_READ)
		return ERR_OP;
	w16(RESULT + 2, f->len);
	for (i = 0; i < f->len >> 2; i++)
		*out++ = otp_read(f->reg + i);
	return 0;
}

void otp_service(uint32_t op, uint32_t where, uint32_t v)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(fields); i++)
		if (fields[i].id == where >> 24) {
			w16(RESULT, serve(op, &fields[i], where & 0xFFFFFF, v));
			return;
		}
	w16(RESULT, ERR_FIELD);
}

#endif

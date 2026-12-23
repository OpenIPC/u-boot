/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"

#if CFG_EFUSE_SERVICE

#define OTP(n)		REG(EFUSE, n)
#define RESULT		0xA0010000u

#define OP_WRITE	1
#define OP_READ		2

#define ERR_FIELD	0xFF01
#define ERR_LENGTH	0xFF02
#define ERR_OP		0xFF03

static const struct field {
	uint8_t id, ops;
	uint16_t len, reg;
} fields[] = {
	{ 0x00, 3, 256, 0x100 }, { 0x01, 3, 4, 0x9C }, { 0x02, 3, 1, 0x8D }, { 0x03, 3, 1, 0x90 },
	{ 0x04, 3, 16, 0xC0 }, { 0x05, 3, 16, 0xF0 }, { 0x06, 3, 2, 0x91 }, { 0x0E, 3, 32, 0x40 },
	{ 0x10, 3, 1, 0x8E }, { 0x11, 2, 6, 0x28 },
};

static void strobe(uint32_t wait, uint32_t last)
{
	w16(OTP(0x01), 0x8000);
	delay_ticks(wait);
	w16(OTP(0x01), 0x8001);
	delay_ticks(wait);
	w16(OTP(0x01), 0x8000);
	delay_ticks(last);
}

static uint8_t otp_read(uint16_t reg)
{
	w16(OTP(0x02), reg);
	delay_ticks(24);
	w16(OTP(0x00), 0x0B);
	delay_ticks(24);
	strobe(24, 60);
	return r16(OTP(0x0F));
}

static void otp_write(uint16_t reg, uint8_t v)
{
	w16(OTP(0x03), reg);
	delay_ticks(TICKS_1MS);
	w16(OTP(0x00), 6);
	delay_ticks(TICKS_1MS);
	w16(OTP(0x04), v);
	delay_ticks(TICKS_1MS);
	w16(OTP(0x05), 0xFF);
	delay_ticks(TICKS_1MS);
	strobe(TICKS_1MS, TICKS_1MS);
}

static uint16_t serve(uint32_t op, const struct field *f, uint32_t at, uint32_t v)
{
	uint8_t b[4];
	uint32_t i, n = 0;

	if (!(op & f->ops))
		return ERR_OP;
	if (op == OP_WRITE) {
		do {
			b[n++] = v;
			v >>= 8;
		} while (v);
		if (at > f->len || n > f->len - at)
			return ERR_LENGTH;
		for (i = 0; i < n; i++)
			otp_write(f->reg + at + i, b[i]);
	} else if (op == OP_READ) {
		w16(RESULT + 2, f->len);
		for (i = 0; i < f->len; i++)
			w8(RESULT + 4 + i, otp_read(f->reg + i));
	}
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

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#if CFG_EFUSE_SERVICE

#define OTP(n)		REG(0x1018, n)
#define RESULT		0xA0010000u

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
	{ 0x00, 0, 0xF9, 0x7FF }, { 0x01, 0, 0x1F9, 0x1F },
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

static uint8_t otp_read(uint16_t reg)
{
	w16(OTP(0x02), reg);
	delay_ticks(24);
	w16(OTP(0x00), 0x950B);
	delay_ticks(24);
	w16(OTP(0x01), 0x8001);
	delay_ticks(60);
	delay_ticks(120);
	return r16(OTP(0x32));
}

static void otp_write(uint16_t reg, uint8_t v)
{
	w16(OTP(0x06), 0xFF02);
	delay_ticks(24);
	w16(OTP(0x00), 0x9506);
	delay_ticks(TICKS_1MS);
	w16(OTP(0x03), reg);
	delay_ticks(TICKS_1MS);
	w16(OTP(0x04), v);
	delay_ticks(TICKS_1MS);
	w16(OTP(0x01), 0x8001);
	delay_ticks(6000);
	delay_ticks(3000);
	delay_ticks(3000);
}

static uint16_t serve(uint32_t op, const struct field *f, uint32_t at, uint32_t v)
{
	volatile uint8_t *out = (volatile uint8_t *)(RESULT + 4);
	uint32_t bits = f->hi + 1 - f->lo, i, n = 0;
	uint8_t mask = (1u << (f->hi + 1)) - (1u << f->lo);
	uint8_t b[4];

	if (!(op & (OP_WRITE | OP_READ)))
		return ERR_OP;
	if (op == OP_WRITE) {
		do {
			b[n++] = v;
			v >>= 8;
		} while (v);
		if (bits < 8) {
			if (n > 1)
				return ERR_VALUE;
			otp_write(f->reg, b[0] & mask);
			return 0;
		}
		if (bits < (n + at) << 3)
			return ERR_LENGTH;
		for (i = 0; i < n; i++)
			otp_write(f->reg + at + i, b[i]);
	} else if (op == OP_READ) {
		if (bits < 8) {
			w16(RESULT + 2, 1);
			out[0] = otp_read(f->reg) & mask;
			return 0;
		}
		w16(RESULT + 2, bits >> 3);
		for (i = 0; i < bits >> 3; i++)
			out[i] = otp_read(f->reg + i);
	}
	return 0;
}

void otp_service(uint32_t op, uint32_t where, uint32_t v)
{
	unsigned int i;

	for (i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
		if (fields[i].id == where >> 24) {
			w16(RESULT, serve(op, &fields[i], where & 0xFFFFFF, v));
			return;
		}
	w16(RESULT, ERR_FIELD);
}

#endif

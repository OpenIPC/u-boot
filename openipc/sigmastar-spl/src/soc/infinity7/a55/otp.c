/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "a55.h"
#include "otp.h"

#if CFG_EFUSE_SERVICE

#define OTP(n)		REG(0x1018, n)
#define RESULT		0xA0010000u

#define OP_WRITE	1
#define OP_READ		2

#define ERR_FIELD	0xFF01
#define ERR_LENGTH	0xFF02
#define ERR_OP		0xFF03

static uint32_t otp_read(uint16_t word)
{
	uint32_t high;

	w16(OTP(0x02), word);
	delay_ticks(24);
	w16(OTP(0x00), 0x950B);
	delay_ticks(24);
	w16(OTP(0x01), 0x8001);
	delay_ticks(OTP_READ_TICKS);
	delay_ticks(120);
	if (OTP_READ_MORE)
		delay_ticks(OTP_READ_MORE);
	high = r16(OTP(0x33));
	return high << 16 | r16(OTP(0x32));
}

static void otp_write(uint16_t word, uint32_t v)
{
	w16(OTP(0x06), 2);
	delay_ticks(24);
	w16(OTP(0x00), 0x9506);
	delay_ticks(TICKS_1MS);
	w16(OTP(0x03), word);
	delay_ticks(TICKS_1MS);
	w16(OTP(0x04), v);
	delay_ticks(TICKS_1MS);
	w16(OTP(0x05), v >> 16);
	delay_ticks(TICKS_1MS);
	w16(OTP(0x01), 0x8001);
	delay_ticks(6000);
	delay_ticks(3000);
	delay_ticks(OTP_WRITE_TICKS);
}

static uint16_t serve(uint32_t op, uint32_t word, uint32_t len, uint32_t at, uint32_t v)
{
	volatile uint32_t *out = (volatile uint32_t *)(RESULT + 4);
	uint32_t i;

	if (!(op & (OP_WRITE | OP_READ)))
		return ERR_OP;
	if (op == OP_WRITE) {
		if (at & 3 || at >= len)
			return ERR_LENGTH;
		otp_write(word + (at >> 2), v);
	} else if (op == OP_READ) {
		w16(RESULT + 2, len);
		for (i = 0; i < len >> 2; i++)
			out[i] = otp_read(word + i);
	}
	return 0;
}

void otp_service(uint32_t op, uint32_t where, uint32_t v)
{
	const struct otp_fields *f;
	unsigned int id = where >> 24;

	for (f = otp_fields; f->len; f++)
		if (id >= f->first && id <= f->last) {
			w16(RESULT, serve(op, f->word + (id - f->first) * f->step, f->len,
					  where & 0xFFFFFF, v));
			return;
		}
	w16(RESULT, ERR_FIELD);
}

#endif

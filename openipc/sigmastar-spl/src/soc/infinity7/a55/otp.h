/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef OTP_H
#define OTP_H

#include <stdint.h>

/* the fields first to last, step words apart, len bytes each; ends with len 0 */
struct otp_fields {
	uint8_t first, last, step;
	uint16_t word, len;
};

extern const struct otp_fields otp_fields[];

#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "../../xz/xz_config.h"

#if CFG_CHAIN_CUST

#define HDR_SIZE	16
#define CUST_MIN	32
#define CUST_MAX	0xF000

#ifdef SOC_CUST_SUM32

static int is_cust(const uint32_t *to)
{
	return to[1] == CUST_MAGIC || to[1] == CUST_PLAIN;
}

static int sum_ok(const uint32_t *to, uint32_t len)
{
	uint32_t i, sum = 0;

	for (i = 4; i < len / 4; i++)
		sum += to[i];
	return sum == to[3];
}

#else

static int is_cust(const uint32_t *to)
{
	return to[1] == CUST_MAGIC;
}

static int sum_ok(const uint32_t *to, uint32_t len)
{
	const uint8_t *p = (const uint8_t *)(to + 4);
	uint16_t crc = 0xFFFF;
	unsigned int i;

	for (len -= 16; len--;) {
		crc ^= *p++;
		for (i = 0; i < 8; i++)
			crc = crc >> 1 ^ (crc & 1 ? 0xA001 : 0);
	}
	return crc == (to[3] & 0xFFFF);
}

#endif

#if CFG_AUTH && !defined(SOC_CUST_OWN_SIGNATURE)
const char *cust_signature(uint32_t at, uint32_t len)
{
	return auth_check(at, len, auth_own_key()) ? "IPL_CUST signature" : 0;
}
#endif

const char *cust_load(const struct store *from, const struct extent *e, uint32_t *entry)
{
	const uint32_t *to = (const uint32_t *)SOC_CUST_ADDR;
	uint32_t len, extra = 0;

	if (from->read(e, 0, SOC_CUST_ADDR, HDR_SIZE))
		return "IPL_CUST does not read";
	if (!is_cust(to))
		return "no IPL_CUST";
	len = to[2] & 0xFFFF;
	if (!len)
		len = CUST_MAX;
	if (len < CUST_MIN)
		return "bad IPL_CUST size";
	if (auth_wanted())
		extra = signed_len(len) - len + SOC_CUST_SIG;
	if (from->read(e, 0, SOC_CUST_ADDR, len + extra))
		return "IPL_CUST does not read";
#if CFG_AUTH
	if (auth_wanted()) {
		const char *why = cust_signature(SOC_CUST_ADDR, len);

		if (why)
			return why;
	}
#endif
	if (!sum_ok(to, len))
		return "bad IPL_CUST checksum";
	miu_flush();
	*entry = SOC_CUST_ADDR;
	return 0;
}

#endif

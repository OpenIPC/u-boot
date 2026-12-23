/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../../common/auth.c"
#include "soc_priv.h"

#if CFG_AUTH && CFG_AUTH_KEY_HASH

#define FUSE_HASH_LOW	REG(EFUSE, 0x16)
#define FUSE_READ	REG(EFUSE, 0x29)
#define FUSE_DATA	REG(EFUSE, 0x2E)
#define FUSE_HASH_HIGH	0x2040
#define FUSE_UNLOCK	(REG(EFUSE, 0x03) + 1)

static uint8_t reg_byte(unsigned int first, unsigned int i)
{
	return r8(first + 2 * i - (i & 1));
}

/* the fuses hold the hash last byte first; one word of it can be given up for other use */
int auth_key_fused(uint32_t key)
{
	uint8_t fused[32], hash[32];
	unsigned int i, bad = 0;
	int partial = r8(REG(EFUSE, 0x04)) & 0x80;

	w8(FUSE_UNLOCK, 1);
	for (i = 0; i < 16; i++)
		fused[i] = reg_byte(FUSE_HASH_LOW, i);
	for (; i < 32; i++) {
		if (!(i & 3)) {
			w16(FUSE_READ, FUSE_HASH_HIGH + i - 16);
			delay_ticks(24);
		}
		fused[i] = reg_byte(FUSE_DATA, i & 3);
	}
	miu_flush();
	sha256(key, 0x100, (uint16_t *)hash);
	w8(FUSE_UNLOCK, 0);
	for (i = 0; i < 32; i++)
		if (!partial || i >> 2 != 1)
			bad |= fused[i] ^ hash[31 - i];
	return bad ? -1 : 0;
}

#endif

#if CFG_AUTH && CFG_CHAIN_CUST

#define KEY_SIZE	0x100

const char *cust_signature(uint32_t at, uint32_t len)
{
	static const uint32_t in_fuses;
	uint32_t key = (uint32_t)&in_fuses;

#if CFG_AUTH_KEY_HASH
	const uint16_t *sizes = (const uint16_t *)(at + 16);

	if (*(const uint32_t *)(at + 4) != CUST_MAGIC || sizes[0] != KEY_SIZE ||
	    len < 32u + sizes[0] + sizes[1])
		return "no key in IPL_CUST";
	key = at + len - sizes[0] - sizes[1];
	if (auth_key_fused(key))
		return "IPL_CUST key";
#endif
	return auth_check(at, len, key) ? "IPL_CUST signature" : 0;
}

#endif

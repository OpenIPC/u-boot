/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../../common/auth.c"

#include "../../../xz/xz_config.h"
#include "soc_priv.h"

#if CFG_AUTH

#define CRYPT_MARK	0x3F
#define CRYPT_ON	'E'
#define DECRYPT_MARKED	1
#define DECRYPT_ALL	2

#define KEY_IN_REGS	0x00
#define KEY_1		0x20
#define KEY_2		0x40
#define AES_ECB		0x0300
#define AES_CBC		0x2300
#define AES_KEY_HALVES	8

static const struct {
	uint16_t key, mode;
} crypt[] = {
	[LINE_SDK] = { KEY_2, AES_ECB },
	[LINE_XM] = { KEY_1, AES_ECB },
	[LINE_NVR] = { KEY_1, AES_CBC },
};

static void aes_reset(void)
{
	unsigned int i;

	w16(AES(0x50), 0x80);
	w16(AES(0x50), 0);
	w16(AES(0x79), 0);
	for (i = 0x51; i < 0x5A; i++)
		w16(AES(i), 0);
	w16(AES(0x79), 0);
	for (i = 0; i < AES_KEY_HALVES; i++)
		w16(AES(0x67 - i), 0);
	for (i = 0; i < AES_KEY_HALVES; i++)
		w16(AES(0x6F - i), 0);
}

static void put32(unsigned int reg, uint32_t v)
{
	w16(AES(reg), v);
	w16(AES(reg + 1), v >> 16);
}

static void aes_decrypt(uint32_t at, uint32_t len, const uint16_t *key)
{
	enum line line = board_find(r8(REG(CHIPTOP, 0x48)))->line;
	uint32_t from = at - DRAM_BASE;
	unsigned int i;

	miu_flush();
	aes_reset();
	put32(0x52, from);
	put32(0x54, len);
	put32(0x56, from);
	put32(0x58, from + len - 1);
	w16(AES(0x79), *key ? KEY_IN_REGS : crypt[line].key);
	for (i = 0; *key && i < AES_KEY_HALVES; i++)
		w16(AES(0x67 - i), swap(key[i]));
	w16(AES(0x51), crypt[line].mode & 0x0200);
	w16(AES(0x51), crypt[line].mode & 0x0300);
	w16(AES(0x51), crypt[line].mode);
	put32(0x54, len);
	w16(AES(0x50), 0x0100);
	w16(AES(0x50), 0x0101);
	settle(0x50, 1);
	while (!(r16(AES(0x7F)) & 1))
		;
	w16(AES(0x50), 0x0100);
	settle(0x50, 1);
	aes_reset();
}

int auth_uimage(uint32_t image, uint32_t len, uint32_t key)
{
	static const uint16_t fused[1];
	const uint8_t *hdr = (const uint8_t *)image;

	image += UIMAGE_HDR;
	len -= UIMAGE_HDR;
	if (CFG_DECRYPT && hdr[CRYPT_MARK] == CRYPT_ON) {
		aes_decrypt(image, len, fused);
		return 0;
	}
	if (auth_check(image, len, key))
		return -1;
	if (CFG_DECRYPT == DECRYPT_ALL)
		aes_decrypt(image, len, (const uint16_t *)(auth_own_key() + 4 * KEY_WORDS));
	return 0;
}

#if CFG_CHAIN_CUST

#define KEY_SIZE	0x100

const char *cust_signature(uint32_t at, uint32_t len)
{
	static const uint32_t fused;
	const uint16_t *sizes = (const uint16_t *)(at + 16);
	uint32_t key = auth_own_key();

	if (*(const uint32_t *)(at + 4) != CUST_MAGIC)
		return "no signed IPL_CUST";
	if (sizes[0]) {
		if (sizes[0] != KEY_SIZE || len < 32u + sizes[0] + sizes[1])
			return "bad IPL_CUST key size";
		key = at + len - sizes[1] - sizes[0];
		memcpy((void *)HEADER_ADDR, (const void *)key, KEY_SIZE);
		memcpy((void *)(HEADER_ADDR + KEY_SIZE),
		       (const void *)(at + len + AUTH_SIG), AUTH_SIG);
		if (auth_check(HEADER_ADDR, KEY_SIZE, (uint32_t)&fused))
			return "IPL_CUST key signature";
	}
	return auth_check(at, len, key) ? "IPL_CUST signature" : 0;
}

#endif

#endif

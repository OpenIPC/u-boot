/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../../common/auth.c"

#if CFG_AUTH

#define CRYPT_MARK	0x3F
#define CRYPT_ON	'E'
#define AES_START	0x0101
#define AES_MODE	0x2300
#define AES_CHAIN	0x0020

static void aes_reset(void)
{
	unsigned int i;

	w16(AES(0x50), 0x80);
	w16(AES(0x50), 0);
	w16(AES(0x79), 0);
	for (i = 0x51; i < 0x5A; i++)
		w16(AES(i), 0);
	for (i = 0x60; i < 0x70; i++)
		w16(AES(i), 0);
}

static void aes_decrypt(uint32_t at, uint32_t len)
{
	uint32_t last;

	aes_reset();
	at -= DRAM_BASE;
	last = at + len - 1;
	w16(AES(0x52), at);
	w16(AES(0x53), at >> 16);
	w16(AES(0x54), len);
	w16(AES(0x55), len >> 16);
	w16(AES(0x56), at);
	w16(AES(0x57), at >> 16);
	w16(AES(0x58), last);
	w16(AES(0x59), last >> 16);
	w16(AES(0x79), AES_CHAIN);
	w16(AES(0x51), 0x0200);
	w16(AES(0x51), 0x0300);
	w16(AES(0x51), AES_MODE);
	w16(AES(0x50), AES_START & 0xFF00);
	w16(AES(0x50), AES_START);
	w16(AES(0x50), AES_START & 0xFF00);
	while (!(r16(AES(0x7F)) & 1))
		;
	aes_reset();
}

int auth_uimage(uint32_t image, uint32_t len, uint32_t key)
{
	if (((const uint8_t *)image)[CRYPT_MARK] != CRYPT_ON || !CFG_DECRYPT)
		return auth_check(image + UIMAGE_HDR, len - UIMAGE_HDR, key);
	miu_flush();
	aes_decrypt(image + UIMAGE_HDR, len - UIMAGE_HDR);
	return 0;
}

#endif

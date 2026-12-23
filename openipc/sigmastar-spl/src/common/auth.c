/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"

#define IMI_BASE	0xA0000000u
#define AUTH_MARK	0xFA
#define AUTH_TRAILER	0x110

uint32_t signed_len(uint32_t len)
{
#ifdef SOC_SIGN_UNPADDED
	return len;
#else
	return (len + 15) & ~15u;
#endif
}

#if CFG_AUTH

#define AES(n)		REG(0x1122, n)
#define SHA_CTRL	AES(0x08)
#define RSA_RAM		AES(0x20)
#define RSA_CTRL	AES(0x28)

#define SIG_HALVES	128
#define KEY_WORDS	64
#define SHA_WORDS	8

#define RAM_OUT		0xC0
#define RAM_SIG		0x80
#define RAM_KEY		0x40
#define RAM_EXP		0x00

static void settle(unsigned int reg, unsigned int n)
{
	for (n += 5; n; n--)
		r16(AES(reg));
}

static void set(unsigned int reg, uint16_t clr, uint16_t bits)
{
	rmw16(AES(reg), clr, bits);
	settle(reg, 1);
}

static void put(unsigned int reg, uint16_t v)
{
	w16(AES(reg), v);
	settle(reg, 1);
}

static uint16_t swap(uint16_t v)
{
	return v << 8 | v >> 8;
}

static void sha_reset(void)
{
	rmw16(SHA_CTRL, 0, 0x80);
	rmw16(SHA_CTRL, 0x80, 0);
	w16(AES(0x5D), 0);
}

static void sha256(uint32_t at, uint32_t len, uint16_t *out)
{
	unsigned int i;

	sha_reset();
	put(0x0A, at);
	put(0x0B, at >> 16 & 0xFFF);
	rmw16(SHA_CTRL, 0, 0x800);
	put(0x0C, len);
	put(0x0D, len >> 16);
	set(0x08, 0, 0x200);
	set(0x08, 0, 0x001);
	while (!(r16(AES(0x0F)) & 1))
		;
	for (i = 0; i < 2 * SHA_WORDS; i++) {
		settle(0x10 + i, 2);
		out[i] = r16(AES(0x10 + i));
	}
	set(0x08, 0x001, 0);
	rmw16(SHA_CTRL, 0x40, 0);
	rmw16(SHA_CTRL, 0, 0x40);
	sha_reset();
}

static void rsa_reset(void)
{
	set(0x28, 0, 1);
	set(0x28, 1, 0);
}

static void rsa_ram(int write)
{
	set(0x21, 2, write ? 2 : 0);
	set(0x21, 0, 4);
	set(0x21, 0, 8);
}

static void rsa_load(uint16_t where, const uint16_t *h, unsigned int halves)
{
	w16(AES(0x22), where);
	rmw16(RSA_RAM, 0, 1);
	while (halves) {
		put(0x23, swap(h[--halves]));
		put(0x24, swap(h[--halves]));
	}
	rmw16(RSA_RAM, 1, 0);
}

static void rsa_exponent(void)
{
	put(0x22, RAM_EXP);
	set(0x20, 0, 1);
	put(0x23, 1);
	put(0x24, 1);
	set(0x20, 1, 0);
}

static void rsa2048(const uint16_t *sig, const uint16_t *key, uint32_t *out)
{
	unsigned int i;

	rsa_reset();
	set(0x28, 0, 0x3F00);
	set(0x28, 2, key ? 0 : 2);
	set(0x28, 0, 4);
	rsa_ram(0);
	rsa_ram(1);
	rsa_load(RAM_SIG, sig, SIG_HALVES);
	if (key) {
		rsa_load(RAM_KEY, key, 2 * KEY_WORDS);
		rsa_exponent();
	}
	rmw16(AES(0x27), 0, 1);
	while (!(r16(AES(0x29)) & 2))
		;
	rsa_ram(0);
	for (i = 0; i < SHA_WORDS; i++) {
		put(0x22, RAM_OUT + i);
		set(0x20, 0, 1);
		settle(0x25, 2);
		out[i] = r16(AES(0x25));
		settle(0x26, 2);
		out[i] |= (uint32_t)r16(AES(0x26)) << 16;
	}
	set(0x20, 1, 0);
	rsa_reset();
}

int auth_check(uint32_t image, uint32_t len, uint32_t key)
{
	uint32_t want[SHA_WORDS], got[SHA_WORDS];
	unsigned int i;

	miu_flush();
	sha256(image, len, (uint16_t *)want);
	rsa2048((const uint16_t *)(image + len),
		*(const uint32_t *)key ? (const uint16_t *)key : 0, got);
	for (i = 0; i < SHA_WORDS; i++)
		if (want[i] != got[i])
			return -1;
	rmw16(REG(0x0012, 0x04), 0, 4);
	return 0;
}

#ifndef SOC_AUTH_UIMAGE
int auth_uimage(uint32_t at, uint32_t len, uint32_t key)
{
#ifdef SOC_SIGN_BODY
	at += UIMAGE_HDR;
	len -= UIMAGE_HDR;
#endif
	return auth_check(at, len, key);
}
#endif

int auth_wanted(void)
{
	return *(volatile uint8_t *)(IMI_BASE + 11) == AUTH_MARK || soc_auth_fused();
}

uint32_t auth_own_key(void)
{
	return IMI_BASE + *(volatile uint16_t *)(IMI_BASE + 8) - AUTH_TRAILER;
}

#else

int auth_wanted(void)
{
	return 0;
}

uint32_t auth_own_key(void)
{
	return 0;
}

#endif

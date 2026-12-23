/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "../../xz/xz_config.h"

#define IMI_BASE	0xA0000000u

uint32_t signed_len(uint32_t len)
{
	return (len + 15) & ~15u;
}

unsigned int auth_sig_len(void)
{
	return r16(SOC_KEY_FUSE) & SOC_KEY_RSA4096 ? 0x200 : 0x100;
}

#if CFG_AUTH

#define AES(n)		REG(0x1122, n)
#define SHA_CTRL	AES(0x08)
#define RSA_RAM		AES(0x20)
#define SIDE		AES(0x5D)

#define SIDE_SHA	0x40
#define SIDE_AES	0x20

#define DIGEST		32
#ifdef SOC_RSA_WIDE
#define RAM_OUT		0x180
#define RAM_SIG		0x000
#define RAM_KEY		0x100
#define RAM_EXP		0x080
#else
#define RAM_OUT		0xC0
#define RAM_SIG		0x80
#define RAM_KEY		0x40
#define RAM_EXP		0x00
#endif

#define KEY_MAX		0x200
#define PSS_END		0xBC
#define PSS_ZEROS	8

#define SCE_LEN		0x20
#define MODE_CTR	1
#define MODE_CBC	2

/* in front of the signature of an encrypted image */
struct sce {
	uint8_t magic[8], unused[2], key, flags, unused2[4], iv[16];
};

static uint8_t sum[DIGEST];
static uint8_t message[KEY_MAX], mask[KEY_MAX + DIGEST];
static uint8_t block[PSS_ZEROS + DIGEST + KEY_MAX] __attribute__((aligned(16)));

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

/* the engines' address of a, and which memory it is in */
static uint32_t bus_addr(uint32_t a, uint16_t side)
{
	int sram = a >= IMI_BASE;

	rmw16(SIDE, side, sram ? side : 0);
	return a - (sram ? IMI_BASE : DRAM_BASE);
}

static int sha256(const void *from, uint32_t len, uint8_t *out)
{
	uint32_t at;
	unsigned int i;
	int ret;

	rmw16(SHA_CTRL, 0x2000, 0x200);
	miu_flush();
	at = bus_addr((uint32_t)from, SIDE_SHA);
	w16(AES(0x0A), at);
	w16(AES(0x0B), at >> 16);
	rmw16(SHA_CTRL, 0, 0x800);
	w16(AES(0x0C), len);
	w16(AES(0x0D), len >> 16);
	rmw16(SHA_CTRL, 0x4000, 0);
	rmw16(SHA_CTRL, 0, 1);
	delay_ticks(TICKS_1US);
	ret = wait_bit(AES(0x0F), 1, 10000 * TICKS_1MS);
	for (i = 0; i < DIGEST; i += 2) {
		uint16_t v = r16(AES(0x10 + i / 2));

		out[DIGEST - 1 - i] = v;
		out[DIGEST - 2 - i] = v >> 8;
	}
	rmw16(SHA_CTRL, 1, 0);
	rmw16(SHA_CTRL, 0x40, 0);
	rmw16(SHA_CTRL, 0, 0x40);
	rmw16(AES(0x0F), 2, 0);
	rmw16(SHA_CTRL, 0, 0x80);
	rmw16(SHA_CTRL, 0x80, 0);
	w16(SIDE, 0);
	return ret;
}

static void rsa_reset(void)
{
	uint32_t start = ticks();

	set(0x28, 0, 1);
	set(0x28, 1, 0);
	while (r16(AES(0x29)) & 4 && ticks() - start < 100 * TICKS_1MS)
		;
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

static int rsa(const uint16_t *sig, const uint16_t *key, uint32_t len)
{
	unsigned int i;
	uint16_t v;
	int ret;

	rsa_reset();
	set(0x28, 0, (len / 4 - 1) << 8);
	set(0x28, 2, key ? 0 : 2);
	set(0x28, 0, 4);
	rsa_ram(1);
	rsa_load(RAM_SIG, sig, len / 2);
	if (key) {
		rsa_load(RAM_KEY, key, len / 2);
		rsa_exponent();
	}
	rmw16(AES(0x27), 0, 1);
	ret = wait_bit(AES(0x29), 2, 1000 * TICKS_1MS);
	rsa_ram(0);
	for (i = 0; i < len; i += 4) {
		put(0x22, RAM_OUT + i / 4);
		set(0x20, 0, 1);
		settle(0x25, 2);
		v = r16(AES(0x25));
		message[len - 1 - i] = v;
		message[len - 2 - i] = v >> 8;
		settle(0x26, 2);
		v = r16(AES(0x26));
		message[len - 3 - i] = v;
		message[len - 4 - i] = v >> 8;
	}
	set(0x20, 1, 0);
	rmw16(AES(0x27), 0, 2);
	rsa_reset();
	return ret;
}

/* RSA-PSS with MGF1, both on SHA-256 */
static int pss_ok(uint32_t len)
{
	uint32_t n = len - DIGEST - 1, i, at, salt;
	const uint8_t *hash = message + n;

	if (message[len - 1] != PSS_END)
		return 0;
	memcpy(block, hash, DIGEST);
	memset(block + DIGEST, 0, 4);
	for (at = 0; at < n; at += DIGEST) {
		block[DIGEST + 3] = at / DIGEST;
		if (sha256(block, DIGEST + 4, mask + at))
			return 0;
	}
	for (i = 0; i < n; i++)
		mask[i] ^= message[i];
	mask[0] &= 0x7F;
	for (i = 0; i < n && !mask[i]; i++)
		;
	if (i == n || mask[i] != 1)
		return 0;
	salt = n - ++i;
	memset(block, 0, PSS_ZEROS);
	memcpy(block + PSS_ZEROS, sum, DIGEST);
	memcpy(block + PSS_ZEROS + DIGEST, mask + i, salt);
	return !sha256(block, PSS_ZEROS + DIGEST + salt, mask) && !memcmp(mask, hash, DIGEST);
}

static int raw_ok(uint32_t len)
{
	uint32_t i;

	if (memcmp(message + len - DIGEST, sum, DIGEST))
		return 0;
	if (message[0] || message[1] != 1 || message[len - DIGEST - 1])
		return 0;
	for (i = 2; i < len - DIGEST - 1; i++)
		if (message[i] != 0xFF)
			return 0;
	return 1;
}

static void aes_reset(void)
{
	unsigned int i;

	w16(AES(0x50), 0x80);
	settle(0x50, 6);
	w16(AES(0x50), 0);
	w16(AES(0x79), 0);
	for (i = 0x51; i <= 0x59; i++)
		w16(AES(i), 0);
	for (i = 0x60; i <= 0x6F; i++)
		w16(AES(i), 0);
}

/* key 1 to 8: AES-128, 9 to 12: AES-256, all from the fuses */
static int aes_decrypt(uint32_t at, uint32_t len, unsigned int mode, unsigned int key,
		       const uint8_t *iv)
{
	uint32_t n, end;
	unsigned int i;
	int ret;

	miu_flush();
	aes_reset();
	if (mode != MODE_CTR && mode != MODE_CBC)
		len = signed_len(len);
	n = bus_addr(at, SIDE_AES);
	end = n + len - 1;
	w16(AES(0x52), n);
	w16(AES(0x53), n >> 16);
	w16(AES(0x54), len);
	w16(AES(0x55), len >> 16);
	w16(AES(0x56), n);
	w16(AES(0x57), n >> 16);
	w16(AES(0x58), end);
	w16(AES(0x59), end >> 16);
	rmw16(AES(0x77), 0x3000, key > 8 ? 0x3000 : 0);
	rmw16(AES(0x79), 0x0460, key < 8 ? key << 5 : key == 8 ? 0x400 : (key << 6) - 0x220);
	if (mode == MODE_CTR || mode == MODE_CBC)
		for (i = 0; i < 8; i++)
			w16(AES(0x6F - i), iv[2 * i] << 8 | iv[2 * i + 1]);
	rmw16(AES(0x51), 0x3200, 0x100 | (mode == MODE_CTR ? 0x1000 : 0x200) |
	      (mode == MODE_CBC ? 0x2000 : 0));
	rmw16(AES(0x50), 0, 0x100);
	set(0x50, 0, 1);
	ret = wait_bit(AES(0x7F), 1, 1000 * TICKS_1MS);
	set(0x50, 1, 0);
	aes_reset();
	return ret;
}

static const struct sce *sce_at(uint32_t at)
{
	return memcmp((const void *)at, "SSTARSBT", 8) ? 0 : (const struct sce *)at;
}

/* the signature follows the image, or an encrypted image's 32 bytes behind it */
int auth_check(uint32_t image, uint32_t len, uint32_t key)
{
	uint32_t n = auth_sig_len(), body = len;
	const struct sce *sce = sce_at(image + len);

	if (sce)
		len += SCE_LEN;
	if (sha256((const void *)image, len, sum) ||
	    rsa((const uint16_t *)(image + len),
		*(const uint32_t *)key ? (const uint16_t *)key : 0, n) ||
	    (!raw_ok(n) && !pss_ok(n)))
		return -1;
	if (sce && sce->flags & 1) {
		static const uint8_t slot[12] = { 9, 10, 11, 12, 1, 2, 3, 4, 5, 6, 7, 8 };
		unsigned int k = sce->key;

		if (body <= UIMAGE_HDR)
			return -1;
		k = k < 4 ? slot[k] : k < 16 ? slot[k - 4] : 9;
		return aes_decrypt(image + UIMAGE_HDR, body - UIMAGE_HDR,
				   sce->flags >> 1 & 3, k, sce->iv);
	}
	return 0;
}

int auth_uimage(uint32_t at, uint32_t len, uint32_t key)
{
	return auth_check(at, len, key);
}

int auth_wanted(void)
{
	return (*(volatile uint8_t *)(IMI_BASE + 11) & 0xFE) == 0xFA || soc_auth_fused();
}

uint32_t auth_own_key(void)
{
	return IMI_BASE + *(volatile uint16_t *)(IMI_BASE + 8) - 0x10 - auth_sig_len();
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

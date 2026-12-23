/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "../../xz/xz_config.h"

#define COMP_NONE	0
#define COMP_DEFLATE	9

#define LOW_RESERVED	0x100000
#define UBOOT_ADDR	0x23E00000u
#define PAYLOAD_ADDR	0x23A00000u
#define PAGE_TABLE	0x20004000u

#define UIMAGE_MAGIC	0x27051956
#define SBOT_TAIL	0x20

#define SECT_NORMAL	0x00001C0Eu
#define SECT_DEVICE	0x00000C16u

static void put_be32(uint8_t *p, uint32_t v)
{
	p[0] = v >> 24;
	p[1] = v >> 16;
	p[2] = v >> 8;
	p[3] = v;
}

static void map(uint32_t dram_size)
{
	volatile uint32_t *t = (volatile uint32_t *)PAGE_TABLE;
	uint32_t mib;

	for (mib = 0; mib < 0x1000; mib++) {
		uint32_t a = mib << 20;
		int cached = a - DRAM_BASE < dram_size || mib == 0xA00;

		t[mib] = a | (cached ? SECT_NORMAL : SECT_DEVICE);
	}
}

static int unpack(const uint8_t *in, uint32_t len, uint32_t to)
{
	struct xz_buf b = {
		.in = in,
		.in_size = len,
		.out = (uint8_t *)to,
		.out_size = UBOOT_MAX,
	};
	struct xz_dec *s;

	heap_reset();
	xz_crc64_init();
	s = xz_dec_init(XZ_SINGLE, 0);
	if (!s)
		return -1;
	return xz_dec_run(s, &b) == XZ_STREAM_END ? (int)b.out_pos : -1;
}

static int overlaps(uint32_t a, uint32_t alen, uint32_t b, uint32_t blen)
{
	return a < b + blen && b < a + alen;
}

struct image {
	uint32_t size, at, to, crc;
	uint8_t comp;
};

static const char *parse(uint8_t *hdr, struct image *m)
{
	uint32_t hcrc = get_be32(hdr + 4);

	if (get_be32(hdr) != UIMAGE_MAGIC)
		return "no U-Boot image";
	m->size = get_be32(hdr + 12);
	m->at = get_be32(hdr + 16);
	m->to = get_be32(hdr + 20);
	m->crc = get_be32(hdr + 24);
	m->comp = hdr[31];
	memset(hdr + 4, 0, 4);
	if (xz_crc32(hdr, UIMAGE_HDR, 0) != hcrc)
		return "bad U-Boot header CRC";
	put_be32(hdr + 4, hcrc);
	if (!m->size || m->size > UBOOT_MAX)
		return "bad U-Boot size";
	if (!m->to)
		m->to = UBOOT_ADDR;
	return 0;
}

static int is_sbot(const uint8_t *hdr)
{
#ifdef SOC_SBOT_IMAGE
	return !memcmp(hdr + 32, "sbot", 4);
#else
	(void)hdr;
	return 0;
#endif
}

const char *uboot_load(const struct store *from, const struct extent *e,
		       uint32_t dram_size, uint32_t *entry)
{
	static const uint8_t xz_magic[] = { 0xFD, '7', 'z', 'X', 'Z', 0 };
	uint8_t *hdr = (uint8_t *)HEADER_ADDR, *data;
	const char *why;
	struct image m;
	uint32_t len, to, at, size, dcrc;
	uint8_t comp;
	int out = 0, wrapped;

	if (from->read(e, 0, HEADER_ADDR, UIMAGE_HDR))
		return "U-Boot does not read";
	why = parse(hdr, &m);
	if (why)
		return why;
	wrapped = is_sbot(hdr);
	len = UIMAGE_HDR + m.size;
#ifndef SOC_SBOT_IMAGE
	if (auth_wanted())
		len = signed_len(len) + SOC_AUTH_SIG;
#endif
	at = m.at;
	to = m.to;
	if (wrapped)
		at = PAYLOAD_ADDR;
	else if (m.comp == COMP_NONE)
		at = to - UIMAGE_HDR;
	else if (!at || overlaps(at, len, to, UBOOT_MAX))
		at = PAYLOAD_ADDR;
	if (to < DRAM_BASE + LOW_RESERVED || to - DRAM_BASE > dram_size - UBOOT_MAX ||
	    at < DRAM_BASE + LOW_RESERVED || at - DRAM_BASE > dram_size - len ||
	    overlaps(to, UBOOT_MAX, HEAP_ADDR, HEAP_SIZE) ||
	    overlaps(at, len, HEAP_ADDR, HEAP_SIZE) ||
	    ((wrapped || m.comp != COMP_NONE) && overlaps(at, len, to, UBOOT_MAX)))
		return "bad U-Boot load address";
	data = (uint8_t *)at + UIMAGE_HDR;
	if (from->read(e, 0, at, len))
		return "U-Boot does not read";
	miu_flush();
#if CFG_AUTH
#ifdef SOC_SBOT_IMAGE
	if (auth_wanted()) {
		uint32_t tail = SOC_AUTH_SIG + SBOT_TAIL;

		if (m.size <= tail || auth_check((uint32_t)data, m.size - tail, auth_own_key()))
			return "U-Boot signature";
	}
#else
	if (auth_wanted() && auth_uimage(at, signed_len(UIMAGE_HDR + m.size), auth_own_key()))
		return "U-Boot signature";
#endif
#endif
	if (wrapped) {
		uint32_t room = m.size;

		why = parse(data, &m);
		if (why)
			return why;
		if (m.to != to || UIMAGE_HDR + m.size > room)
			return "bad U-Boot inside the signed image";
		data += UIMAGE_HDR;
		if (m.comp == COMP_NONE) {
			memcpy((void *)to, data, m.size);
			data = (uint8_t *)to;
		}
	}
	size = m.size;
	dcrc = m.crc;
	comp = m.comp;

	map(dram_size);
	mmu_on(PAGE_TABLE);
	if (xz_crc32(data, size, 0) != dcrc)
		why = "bad U-Boot data CRC";
	else if (comp == COMP_NONE)
		out = size;
	else if (CFG_INFLATE && comp == COMP_DEFLATE)
		out = inflate(data, size, (uint8_t *)to, UBOOT_MAX);
	else if (!memcmp(data, xz_magic, sizeof(xz_magic)))
		out = unpack(data, size, to);
	else
		why = "U-Boot compression not supported";
	if (!why && out <= 0)
		why = "U-Boot does not unpack";
	mmu_off();
	miu_flush();
	*entry = to;
	return why;
}

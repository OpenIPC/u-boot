/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "../../xz/xz_config.h"

#if CFG_LZ4

#define MAGIC		0x184D2204
#define MAGIC_LEGACY	0x184C2102
#define LEGACY_BLOCK	0x800000
#define FLAG_VERSION	0xC0
#define VERSION_1	0x40
#define FLAG_BLOCK_SUM	0x10
#define FLAG_SIZE	0x08
#define FLAG_DICT	0x01
#define STORED		0x80000000u
#define MIN_MATCH	4

static int length(const uint8_t **in, const uint8_t *end, uint32_t *n)
{
	uint8_t b;

	if (*n != 15)
		return 0;
	do {
		if (*in == end)
			return -1;
		b = *(*in)++;
		*n += b;
	} while (b == 255);
	return 0;
}

static uint8_t *block(const uint8_t *in, uint32_t len, uint8_t *start, uint8_t *out,
		      const uint8_t *out_end)
{
	const uint8_t *end = in + len;

	while (in < end) {
		uint8_t token = *in++;
		uint32_t n = token >> 4, back;

		if (length(&in, end, &n) || n > (uint32_t)(end - in) ||
		    n > (uint32_t)(out_end - out))
			return 0;
		while (n--)
			*out++ = *in++;
		if (in == end)
			break;
		if (end - in < 2)
			return 0;
		back = in[0] | in[1] << 8;
		in += 2;
		n = token & 15;
		if (length(&in, end, &n))
			return 0;
		n += MIN_MATCH;
		if (!back || back > (uint32_t)(out - start) || n > (uint32_t)(out_end - out))
			return 0;
		for (; n--; out++)
			*out = out[-(int32_t)back];
	}
	return out;
}

int lz4(const uint8_t *in, uint32_t in_len, uint8_t *out, uint32_t out_max)
{
	const uint8_t *end = in + in_len, *out_end = out + out_max;
	uint8_t *start = out, flags = 0;
	uint32_t magic, len, header = 4, tail = 0;

	if (in_len < 8)
		return -1;
	magic = get_le32(in);
	if (magic == MAGIC) {
		flags = in[4];
		if ((flags & FLAG_VERSION) != VERSION_1 || flags & FLAG_DICT)
			return -1;
		header = 7 + (flags & FLAG_SIZE ? 8 : 0);
		tail = flags & FLAG_BLOCK_SUM ? 4 : 0;
	} else if (magic != MAGIC_LEGACY) {
		return -1;
	}
	if (header > in_len)
		return -1;
	for (in += header; end - in >= 4; in += len + tail) {
		uint8_t *was = out;
		int stored;

		len = get_le32(in);
		in += 4;
		if (!len && magic == MAGIC)
			return out - start;
		stored = magic == MAGIC && len & STORED;
		if (stored)
			len &= ~STORED;
		if (len > (uint32_t)(end - in) || tail > end - in - len)
			return -1;
		if (stored) {
			if (len > (uint32_t)(out_end - out))
				return -1;
			memcpy(out, in, len);
			out += len;
			continue;
		}
		out = block(in, len, start, out, out_end);
		if (!out)
			return -1;
		if (magic == MAGIC_LEGACY && out - was != LEGACY_BLOCK)
			break;
	}
	return magic == MAGIC_LEGACY ? out - start : -1;
}

#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"

#if CFG_INFLATE

#define MAX_BITS	15
#define LITERALS	288
#define DISTANCES	32
#define LENGTH_CODES	19
#define END_OF_BLOCK	256

struct stream {
	const uint8_t *in, *in_end;
	uint8_t *out, *out_start, *out_end;
	uint32_t bits;
	unsigned int have;
	int bad;
};

struct code {
	uint16_t count[MAX_BITS + 1];
	uint16_t symbol[LITERALS];
};

static uint32_t take(struct stream *s, unsigned int n)
{
	uint32_t v;

	while (s->have < n) {
		if (s->in == s->in_end) {
			s->bad = 1;
			return 0;
		}
		s->bits |= (uint32_t)*s->in++ << s->have;
		s->have += 8;
	}
	v = s->bits & ((1u << n) - 1);
	s->bits >>= n;
	s->have -= n;
	return v;
}

static int build(struct code *c, const uint8_t *len, unsigned int n)
{
	uint16_t at[MAX_BITS + 1];
	int left = 1;
	unsigned int i;

	for (i = 0; i <= MAX_BITS; i++)
		c->count[i] = 0;
	for (i = 0; i < n; i++)
		c->count[len[i]]++;
	c->count[0] = 0;
	at[1] = 0;
	for (i = 1; i <= MAX_BITS; i++) {
		left = (left << 1) - c->count[i];
		if (left < 0)
			return -1;
		if (i < MAX_BITS)
			at[i + 1] = at[i] + c->count[i];
	}
	for (i = 0; i < n; i++)
		if (len[i])
			c->symbol[at[len[i]]++] = i;
	return 0;
}

static unsigned int decode(struct stream *s, const struct code *c)
{
	unsigned int code = 0, first = 0, index = 0, i;

	for (i = 1; i <= MAX_BITS && !s->bad; i++) {
		code |= take(s, 1);
		if (code < first + c->count[i])
			return c->symbol[index + code - first];
		index += c->count[i];
		first = (first + c->count[i]) << 1;
		code <<= 1;
	}
	s->bad = 1;
	return END_OF_BLOCK;
}

static void copy_match(struct stream *s, uint32_t len, uint32_t dist)
{
	if (dist > (uint32_t)(s->out - s->out_start) ||
	    len > (uint32_t)(s->out_end - s->out)) {
		s->bad = 1;
		return;
	}
	while (len--) {
		*s->out = *(s->out - dist);
		s->out++;
	}
}

static void compressed(struct stream *s, const struct code *lit, const struct code *dist)
{
	static const uint16_t len_base[] = {
		3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
		35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258,
	};
	static const uint8_t len_extra[] = {
		0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
		3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
	};

	while (!s->bad) {
		unsigned int sym = decode(s, lit), d, extra;
		uint32_t len, base;

		if (sym == END_OF_BLOCK)
			return;
		if (sym < END_OF_BLOCK) {
			if (s->out == s->out_end)
				s->bad = 1;
			else
				*s->out++ = sym;
			continue;
		}
		sym -= END_OF_BLOCK + 1;
		if (sym >= sizeof(len_extra)) {
			s->bad = 1;
			return;
		}
		len = len_base[sym] + take(s, len_extra[sym]);
		d = decode(s, dist);
		if (s->bad || d > 29) {
			s->bad = 1;
			return;
		}
		extra = d < 4 ? 0 : (d >> 1) - 1;
		base = d < 4 ? d + 1 : ((2 + (d & 1)) << extra) + 1;
		copy_match(s, len, base + take(s, extra));
	}
}

static void stored(struct stream *s)
{
	uint32_t len;

	take(s, s->have & 7);
	len = take(s, 16);
	if (take(s, 16) != (len ^ 0xFFFF))
		s->bad = 1;
	while (!s->bad && len--) {
		if (s->out == s->out_end)
			s->bad = 1;
		else
			*s->out++ = take(s, 8);
	}
}

static void fixed_codes(struct code *lit, struct code *dist)
{
	uint8_t len[LITERALS];
	unsigned int i;

	for (i = 0; i < LITERALS; i++)
		len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
	build(lit, len, LITERALS);
	for (i = 0; i < DISTANCES; i++)
		len[i] = 5;
	build(dist, len, DISTANCES);
}

static void dynamic_codes(struct stream *s, struct code *lit, struct code *dist)
{
	static const uint8_t order[LENGTH_CODES] = {
		16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15,
	};
	uint8_t len[LITERALS + DISTANCES];
	unsigned int nlit = take(s, 5) + 257, ndist = take(s, 5) + 1;
	unsigned int n = take(s, 4) + 4, i;

	for (i = 0; i < LENGTH_CODES; i++)
		len[order[i]] = i < n ? take(s, 3) : 0;
	if (nlit > LITERALS || build(lit, len, LENGTH_CODES)) {
		s->bad = 1;
		return;
	}
	for (i = 0; i < nlit + ndist && !s->bad;) {
		unsigned int sym = decode(s, lit), rep = 1;
		uint8_t v = sym;

		if (sym == 16) {
			if (!i) {
				s->bad = 1;
				return;
			}
			v = len[i - 1];
			rep = 3 + take(s, 2);
		} else if (sym > 16) {
			v = 0;
			rep = sym == 17 ? 3 + take(s, 3) : 11 + take(s, 7);
		}
		if (i + rep > nlit + ndist) {
			s->bad = 1;
			return;
		}
		while (rep--)
			len[i++] = v;
	}
	if (s->bad || build(lit, len, nlit) || build(dist, len + nlit, ndist))
		s->bad = 1;
}

int inflate(const uint8_t *in, uint32_t in_len, uint8_t *out, uint32_t out_max)
{
	static struct code lit, dist;
	struct stream s = {
		.in = in, .in_end = in + in_len,
		.out = out, .out_start = out, .out_end = out + out_max,
	};
	uint32_t last, type;

	do {
		last = take(&s, 1);
		type = take(&s, 2);
		if (type == 0) {
			stored(&s);
		} else if (type == 3) {
			s.bad = 1;
		} else {
			if (type == 1)
				fixed_codes(&lit, &dist);
			else
				dynamic_codes(&s, &lit, &dist);
			if (!s.bad)
				compressed(&s, &lit, &dist);
		}
	} while (!last && !s.bad);
	return s.bad ? -1 : s.out - out;
}

#endif

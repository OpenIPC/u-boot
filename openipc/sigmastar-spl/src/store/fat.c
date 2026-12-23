/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stddef.h>
#include "sdmmc.h"

void *memcpy(void *d, const void *s, size_t n);

#define ENTRY		32
#define DIR_SECTORS	4096
#define LOGICAL_MAX	32
#define TABLE_MAX	0x200000
#define ATTR_LABEL	0x08
#define ATTR_DIR	0x10
#define NONE		0xFFFFFFFFu

static uint32_t le16(const uint8_t *p)
{
	return p[0] | p[1] << 8;
}

static uint32_t le32(const uint8_t *p)
{
	return le16(p) | le16(p + 2) << 16;
}

static const uint8_t *sector(struct fat *f, uint32_t at)
{
	if (f->in_data != at) {
		f->in_data = NONE;
		if (f->read(at, f->buf, 1))
			return 0;
		f->in_data = at;
	}
	return f->buf;
}

/* 0 at the end of the chain and for anything that is not a cluster */
static uint32_t next(struct fat *f, uint32_t cluster)
{
	uint32_t bit = f->bits == 12 ? cluster * 12 : 0, v = 0, i, at;
	uint32_t byte = f->bits == 12 ? bit / 8 : cluster * (f->bits / 8);
	uint8_t *table = f->buf + SECTOR;

	for (i = 0; i < (f->bits + 7u) / 8; i++, byte++) {
		at = byte / SECTOR;
		if (at >= f->table_sectors)
			return 0;
		if (f->in_table != at) {
			f->in_table = NONE;
			if (f->read(f->table + at, table, 1))
				return 0;
			f->in_table = at;
		}
		v |= (uint32_t)table[byte % SECTOR] << 8 * i;
	}
	if (f->bits == 12)
		v = v >> bit % 8 & 0xFFF;
	v &= 0x0FFFFFFF;
	return v >= 2 && v <= f->last ? v : 0;
}

static uint32_t cluster_at(const struct fat *f, uint32_t cluster)
{
	return f->data + ((cluster - 2) << f->shift);
}

static int mount(struct fat *f, uint32_t at)
{
	const uint8_t *b = sector(f, at);
	uint32_t total, tables, meta, reserved, per;

	if (!b || le16(b + 510) != 0xAA55 || le16(b + 11) != SECTOR)
		return -1;
	per = b[13];
	reserved = le16(b + 14);
	tables = b[16];
	f->root_sectors = (le16(b + 17) + SECTOR / ENTRY - 1) / (SECTOR / ENTRY);
	total = le16(b + 19);
	if (!total)
		total = le32(b + 32);
	f->table_sectors = le16(b + 22);
	f->bits = 0;
	f->root = 0;
	if (!f->table_sectors) {
		f->bits = 32;
		f->table_sectors = le32(b + 36);
		f->root = le32(b + 44);
	}
	if (!per || per & (per - 1) ||
	    !reserved || !tables || !f->table_sectors || at + total < at ||
	    f->table_sectors > TABLE_MAX)
		return -1;
	for (f->shift = 0; per >> f->shift > 1; f->shift++)
		;
	meta = reserved + tables * f->table_sectors + f->root_sectors;
	if (meta >= total)
		return -1;
	f->last = ((total - meta) >> f->shift) + 1;
	if (!f->bits)
		f->bits = f->last < 4086 ? 12 : 16;
	if (f->last < 2 || f->last > 0x0FFFFFF6)
		return -1;
	f->table = at + reserved;
	f->in_table = NONE;
	f->data = at + meta;
	if (f->bits == 32)
		return f->root < 2 || f->root > f->last ? -1 : 0;
	f->root = f->data - f->root_sectors;
	return 0;
}

static int same_name(const uint8_t *e, const char *name)
{
	unsigned int i;

	for (i = 0; i < 11; i++)
		if (e[i] != (i < 8 && *name ? (uint8_t)*name++ : ' '))
			return 0;
	return !*name;
}

static int look_in(struct fat *f, uint32_t at, const char *name)
{
	uint32_t cluster, i, k, n;
	const uint8_t *e;

	if (mount(f, at))
		return -1;
	cluster = f->bits == 32 ? f->root : 0;
	at = cluster ? cluster_at(f, cluster) : f->root;
	n = cluster ? DIR_SECTORS : f->root_sectors;
	for (i = 0; i < n; i++, at++) {
		if (cluster && i && !(i & ((1 << f->shift) - 1))) {
			cluster = next(f, cluster);
			if (!cluster)
				return -1;
			at = cluster_at(f, cluster);
		}
		e = sector(f, at);
		if (!e)
			return -1;
		for (k = 0; k < SECTOR; k += ENTRY, e += ENTRY) {
			if (!e[0])
				return -1;
			if (e[11] & (ATTR_LABEL | ATTR_DIR) || !same_name(e, name))
				continue;
			f->file = le16(e + 26);
			if (f->bits == 32)
				f->file |= le16(e + 20) << 16;
			f->size = le32(e + 28);
			f->index = 0;
			f->cluster = f->file;
			if (f->size && f->file >= 2 && f->file <= f->last)
				return 0;
		}
	}
	return -1;
}

static int is_extended(uint8_t type)
{
	return type == 0x05 || type == 0x0F || type == 0x85;
}

static int look_in_logical(struct fat *f, uint32_t base, const char *name)
{
	uint32_t at = base, start, link;
	unsigned int i;
	const uint8_t *b;

	for (i = 0; i < LOGICAL_MAX; i++) {
		b = sector(f, at);
		if (!b || le16(b + 510) != 0xAA55)
			return -1;
		start = b[446 + 4] ? le32(b + 446 + 8) : 0;
		link = is_extended(b[462 + 4]) ? le32(b + 462 + 8) : 0;
		if (start && !look_in(f, at + start, name))
			return 0;
		if (!link)
			return -1;
		at = base + link;
	}
	return -1;
}

void fat_start(struct fat *f)
{
	f->in_data = NONE;
	f->in_table = NONE;
	f->size = 0;
}

int fat_find(struct fat *f, const char *name)
{
	uint32_t start[4];
	uint8_t type[4];
	const uint8_t *b;
	unsigned int i;

	if (!look_in(f, 0, name))
		return 0;
	b = sector(f, 0);
	if (!b || le16(b + 510) != 0xAA55)
		return -1;
	for (i = 0, b += 446; i < 4; i++, b += 16) {
		type[i] = b[0] & 0x7F ? 0 : b[4];
		start[i] = le32(b + 8);
	}
	for (i = 0; i < 4; i++) {
		if (!type[i] || !start[i])
			continue;
		if (!(is_extended(type[i]) ? look_in_logical(f, start[i], name) :
		      look_in(f, start[i], name)))
			return 0;
	}
	return -1;
}

static int seek(struct fat *f, uint32_t index)
{
	if (index < f->index || !f->cluster) {
		f->index = 0;
		f->cluster = f->file;
	}
	for (; f->index < index; f->index++) {
		f->cluster = next(f, f->cluster);
		if (!f->cluster)
			return -1;
	}
	return 0;
}

int fat_read(struct fat *f, uint32_t from, void *to, uint32_t len)
{
	uint32_t shift = f->shift + SECTOR_SHIFT, in, at, n, want, follow;
	uint8_t *out = to;
	const uint8_t *b;

	if (len > f->size || from > f->size - len)
		return -1;
	while (len) {
		if (seek(f, from >> shift))
			return -1;
		in = from & ((1u << shift) - 1);
		at = cluster_at(f, f->cluster) + in / SECTOR;
		if (from % SECTOR || len < SECTOR || (uintptr_t)out % 64) {
			b = sector(f, at);
			if (!b)
				return -1;
			n = SECTOR - from % SECTOR;
			if (n > len)
				n = len;
			memcpy(out, b + from % SECTOR, n);
		} else {
			want = len / SECTOR;
			if (want > SD_MAX_SECTORS)
				want = SD_MAX_SECTORS;
			n = (1u << f->shift) - in / SECTOR;
			while (n < want) {
				follow = next(f, f->cluster);
				if (follow != f->cluster + 1)
					break;
				f->cluster = follow;
				f->index++;
				n += 1u << f->shift;
			}
			if (n > want)
				n = want;
			if (f->read(at, out, n))
				return -1;
			n *= SECTOR;
		}
		from += n;
		out += n;
		len -= n;
	}
	return 0;
}

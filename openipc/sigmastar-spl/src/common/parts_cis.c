/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "../../xz/xz_config.h"

#if CFG_PARTS

#define PARTS_ADDR	0xA0018000u
#define PARTS_MAX	0x800
#define PARTS_POINTER	0x0008
#define PARTS_STEP	0x1000
#define PARTS_END	0x10000
#define PARTS_DEFAULT	0x21000

struct part {
	char name[16];
	uint8_t copy, backup, active, type;
	uint32_t at, size;
	uint8_t reserved[4];
};

struct parts {
	uint8_t magic[16];
	uint32_t sum, len;
	struct part part[];
};

_Static_assert(sizeof(struct part) == 32, "partition table layout");

static const struct parts *parts;
static int looked;

static uint32_t parts_sum(const struct parts *p)
{
	const uint8_t *b = (const uint8_t *)&p->len, *end = (const uint8_t *)p->part + p->len;
	uint32_t sum = 0;

	while (b < end)
		sum += *b++;
	return sum;
}

static void parts_look(int (*read)(uint32_t from, uint32_t to, uint32_t len))
{
	static const uint8_t magic[] = "SSTARSEMICIS0001";
	const struct parts *p = (const struct parts *)PARTS_ADDR;
	uint32_t at = 0;

	if (read(PARTS_POINTER, (uint32_t)&at, 2))
		return;
	for (at = (at + PARTS_STEP - 1) & ~(PARTS_STEP - 1); at < PARTS_END; at += PARTS_STEP)
		if (read(at, PARTS_ADDR, 24) || !memcmp(p->magic, magic, 16))
			break;
	if (memcmp(p->magic, magic, 16))
		at = PARTS_DEFAULT;
	if (read(at, PARTS_ADDR, PARTS_MAX) || memcmp(p->magic, magic, 16))
		return;
	if (p->len > PARTS_MAX - sizeof(*p) || parts_sum(p) != p->sum) {
		print("bad partition table\r\n");
		return;
	}
	parts = p;
}

static int same_name(const char *a, const char *b)
{
	unsigned int i;

	for (i = 0; i < 16; i++) {
		if (a[i] != b[i])
			return 0;
		if (!a[i])
			return 1;
	}
	return 1;
}

int parts_cis_find(int (*read)(uint32_t from, uint32_t to, uint32_t len),
		   struct extent *e, int copy)
{
	unsigned int i;

	if (!looked) {
		looked = 1;
		parts_look(read);
	}
	if (!parts)
		return 1;
	for (i = 0; i < parts->len / sizeof(struct part); i++) {
		const struct part *p = &parts->part[i];

		if (same_name(p->name, e->name) &&
		    (copy < 0 ? p->active == 1 : p->copy == copy)) {
			e->at = p->at;
			e->size = p->size;
			e->copy = p->copy;
			e->backup = p->backup;
			return 0;
		}
	}
	return -1;
}

#endif

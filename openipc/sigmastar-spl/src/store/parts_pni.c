/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "nand.h"
#include "../../xz/xz_config.h"

#define NEW_LEN		0x800
#define OLD_LEN		0x200
#define SNIF_PAGES	6
#define UIMAGE_MAGIC	0x56190527	/* as read */
#define HUNT_BLOCKS	10

struct part {
	char name[16];
	uint8_t copy, backup, active, group;
	uint32_t at, size;
	uint8_t reserved[4];
};

struct parts {
	uint8_t magic[16];
	uint32_t sum, len;
	struct part part[];
};

struct old_part {
	uint16_t block, blocks, type, spares;
};

struct old_parts {
	uint32_t sum;
	uint16_t geometry[4], count, reserved;
	struct old_part part[];
};

_Static_assert(sizeof(struct part) == 32, "partition table layout");
_Static_assert(sizeof(struct old_parts) == 16, "partition table layout");

#define OLD_TABLE	(SOC_NAND_PARTS == NAND_PARTS_OLD)

static struct parts *const parts = (struct parts *)SOC_NAND_TABLE;
static const struct old_parts *const old = (const struct old_parts *)SOC_NAND_TABLE;
static uint8_t looked, found, own_blocks;

static uint32_t sum(const void *from, uint32_t len)
{
	const uint8_t *b = from;
	uint32_t s = 0;

	while (len--)
		s += *b++;
	return s;
}

static int has_magic(void)
{
	return !memcmp(parts->magic, "SSTARSEMICIS0001", 16);
}

static int is_good(void)
{
	if (OLD_TABLE)
		return old->sum == sum(&old->geometry, OLD_LEN - 4) && old->count &&
		       old->count <= (OLD_LEN - sizeof(*old)) / sizeof(old->part[0]);
	return has_magic() && parts->len <= NEW_LEN - sizeof(*parts) &&
	       parts->sum == sum(&parts->len, parts->len + 4);
}

static int page_get(uint32_t page)
{
	int ret = nand_page_read(page, 0, SOC_NAND_TABLE, OLD_TABLE ? OLD_LEN : NEW_LEN);

	return ret > NAND_CORRECTED ? -1 : is_good() ? 1 : 0;
}

/* the first bad block of len good bytes from at on, or -1 */
static uint32_t first_bad(uint32_t at, uint32_t len)
{
	uint32_t block = at >> nand.block_shift;
	uint32_t end = (at + len + (1 << nand.block_shift) - 1) >> nand.block_shift;

	for (; block < end; block++)
		if (nand_block_bad(block))
			return block << nand.block_shift;
	return ~0u;
}

/* the partition grows over its bad blocks, or starts after them; returns the bytes lost */
static uint32_t stretch(uint32_t *at, uint32_t *size)
{
	uint32_t from = *at, left = *size, lost = 0, bad;

	while ((bad = first_bad(from, left)) != ~0u) {
		left -= bad - from;
		from = bad + (1 << nand.block_shift);
		lost += 1 << nand.block_shift;
		if (bad == *at)
			*at = from;
		else
			*size += 1 << nand.block_shift;
	}
	return lost;
}

/* a group was written in one go, so its bad blocks move all that follows in it */
static int adjust_groups(void)
{
	struct part *end = parts->part + parts->len / sizeof(struct part), *p, *last;
	uint32_t lost;
	int changed = 0;

	for (p = parts->part; p < end; p = last + 1) {
		last = p;
		if (!p->group)
			continue;
		for (lost = 0;; last++) {
			last->at += lost;
			lost += stretch(&last->at, &last->size);
			if (last + 1 == end || last[1].group != p->group)
				break;
		}
		changed |= lost != 0;
		for (struct part *q = last; lost && q >= p; q--) {
			uint32_t n = lost < q->size ? lost : q->size;

			q->size -= n;
			lost -= n;
		}
	}
	return changed;
}

static int same_name(const char *a, const char *b)
{
	unsigned int i;

	for (i = 0; i < 16 && a[i] == b[i]; i++)
		if (!a[i])
			return 1;
	return i == 16;
}

static struct part *named(const char *name, int copy)
{
	unsigned int i;

	for (i = 0; i < parts->len / sizeof(struct part); i++) {
		struct part *p = &parts->part[i];

		if (same_name(p->name, name) &&
		    (copy < 0 ? p->active : p->copy == copy))
			return p;
	}
	return 0;
}

/* the same for tables without groups: IPL, IPL_CUST and UBOOT next to each other */
static int adjust_stages(int copy)
{
	static const char *const names[] = { "IPL", "IPL_CUST", "UBOOT" };
	struct part *p[3];
	uint32_t at, end;
	unsigned int i;

	for (i = 0; i < 3; i++) {
		p[i] = named(names[i], copy);
		if (!p[i] || p[i]->group || (i && p[i]->at != p[i - 1]->at + p[i - 1]->size))
			return 0;
	}
	at = p[0]->at;
	end = p[2]->at + p[2]->size;
	if (first_bad(at, end - at) == ~0u)
		return 0;
	for (i = 0; i < 3; i++) {
		p[i]->at = at;
		if (i < 2)
			stretch(&p[i]->at, &p[i]->size);
		else
			while (p[i]->at < end && nand_block_bad(p[i]->at >> nand.block_shift))
				p[i]->at += 1 << nand.block_shift;
		if (p[i]->at > end)
			p[i]->at = end;
		if (i == 2 || p[i]->size > end - p[i]->at)
			p[i]->size = end - p[i]->at;
		at = p[i]->at + p[i]->size;
	}
	return 1;
}

static int adjust(void)
{
	int changed = adjust_stages(0);

	changed |= adjust_stages(1);
	changed |= adjust_groups();
	if (changed) {
		print("partitions moved over bad blocks\r\n");
		parts->sum = sum(&parts->len, parts->len + 4);
	}
	return 1;
}

static int look_old(void)
{
	uint32_t block;

	for (block = 0; block < NAND_CIS_BLOCKS; block += 2)
		if (page_get(block * nand.pages + 1) > 0)
			return 1;
	return 0;
}

static int look_sni(void)
{
	int block, ret;

	for (block = 0; block < NAND_CIS_BLOCKS; block += 2) {
		if (nand_block_bad(block))
			continue;
		ret = page_get((block + 1) * nand.pages - 1);
		if (ret > 0) {
			own_blocks = 1;
			return 1;
		}
		if (!ret)
			break;
	}
	for (block = NAND_CIS_BLOCKS - 1; block >= 0; block = block == 1 ? 8 : block - 2)
		if (!nand_block_bad(block) && page_get(block * nand.pages + 1) > 0) {
#if CFG_NAND_TABLE_UPDATE
			adjust();
			own_blocks = nand.own_record && nand_table_store(block);
			return 1;
#else
			return adjust();
#endif
		}
	return 0;
}

static int look_snif(void)
{
	uint32_t block, page;

	for (block = 0; block < NAND_CIS_BLOCKS; block += 2)
		for (page = 0; page < SNIF_PAGES; page++)
			if (page_get(block * nand.pages + page) > 0)
				return nand.own_record ? 1 : adjust();
	return 0;
}

static void look(void)
{
	looked = 1;
	if (CFG_PARTS)
		found = OLD_TABLE ? look_old() :
			SOC_NAND_PARTS == NAND_PARTS_SNI ? look_sni() : look_snif();
#if CFG_NAND_BBT
	if (found && own_blocks) {
		struct extent cis = { .name = "CIS" };

		if (!parts_pni_find(&cis, -1))
			nand_bbt_init(&cis);
	}
#endif
}

static int find_new(struct extent *e, int copy)
{
	const struct part *p = named(e->name, copy);

	if (!p || !p->size)
		return -1;
	e->at = p->at;
	e->size = p->size;
	e->copy = p->copy;
	e->backup = p->backup;
	return 0;
}

static int find_old(struct extent *e, int copy)
{
	static const struct {
		char name[9];
		uint8_t type;
	} types[] = { { "IPL_CUST", 1 }, { "IPL", 3 }, { "UBOOT", 6 }, { "ENV", 13 } };
	unsigned int i, n = 0, type = 0;
	int ret = -1;

	for (i = 0; i < ARRAY_SIZE(types); i++)
		if (same_name(types[i].name, e->name))
			type = types[i].type;
	for (i = 0; type && i < old->count; i++) {
		const struct old_part *p = &old->part[i];

		if (p->type != type)
			continue;
		if (ret && (int)n >= copy) {
			e->at = p->block << nand.block_shift;
			e->size = (p->blocks + p->spares) << nand.block_shift;
			e->copy = e->backup = n;
			ret = 0;
		} else if (!ret) {
			e->backup = n;
			break;
		}
		n++;
	}
	return ret;
}

static int has_hint(const struct extent *e)
{
	return SOC_NAND_HINT && same_name(e->name, "UBOOT") && nand.info && nand.info->bl1;
}

static int find_default(struct extent *e, int copy)
{
	uint32_t block = SOC_NAND_CUST, second = SOC_NAND_CUST2;

	if (same_name(e->name, "UBOOT")) {
		block = SOC_NAND_UBOOT;
		second = SOC_NAND_UBOOT2;
	}
	if (has_hint(e) && nand.info->uboot) {
		block = nand.info->uboot;
		second = block + SOC_NAND_HINT;
	}
	e->at = (copy > 0 ? second : block) << nand.block_shift;
	e->size = UBOOT_MAX;
	e->copy = copy > 0;
	e->backup = 1;
	return 0;
}

/* U-Boot may begin in one of the ten blocks after its place */
static void hunt(struct extent *e)
{
	const uint32_t first = e->at >> nand.block_shift;
	uint32_t block, magic;

	for (block = first; block < first + HUNT_BLOCKS; block++)
		if (nand_page_read(block * nand.pages, 0, (uint32_t)&magic, 4) <= NAND_CORRECTED &&
		    magic == UIMAGE_MAGIC) {
			if (block >= first + (e->size >> nand.block_shift))
				e->size = UBOOT_MAX;
			e->at = block << nand.block_shift;
			return;
		}
}

int parts_pni_find(struct extent *e, int copy)
{
	int ret;

	if (!looked) {
		look();
		if (!found)
			print("no partition table\r\n");
	}
	if (!found || has_hint(e))
		ret = find_default(e, copy);
	else
		ret = OLD_TABLE ? find_old(e, copy) : find_new(e, copy);
	if (!ret && (!found || SOC_NAND_HINT) && same_name(e->name, "UBOOT"))
		hunt(e);
	return ret;
}

#if CFG_NAND_SCRUB
void parts_pni_switch(const struct extent *e)
{
	unsigned int i;

	print("the backup is the active copy now\r\n");
	for (i = 0; i < parts->len / sizeof(struct part); i++)
		if (same_name(parts->part[i].name, e->name))
			parts->part[i].active = parts->part[i].copy == e->backup;
	parts->sum = sum(&parts->len, parts->len + 4);
	nand_table_replace();
}
#endif

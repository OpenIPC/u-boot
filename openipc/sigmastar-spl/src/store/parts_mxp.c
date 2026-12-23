/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "../../xz/xz_config.h"

#if CFG_PARTS

#define MXP_MAX		30
#define TYPE_FREE	0

#ifndef SOC_MXP_PLACES
#define SOC_MXP_PLACES	0xA000, 0xC000, 0xF000, 0x20000, 0x40000, 0x80000
#endif

struct mxp {
	char magic[4];
	uint8_t version, type, format, reserved;
	uint64_t at, size;
	uint8_t reserved2[8];
	char name[16];
	uint8_t reserved3[0x4C];
	char tail[5];
	uint8_t reserved4[7];
};

_Static_assert(sizeof(struct mxp) == 0x88, "partition record layout");

typedef int (*reader)(uint32_t from, uint32_t to, uint32_t len);

static struct mxp rec;

static int record(reader read, uint32_t base, unsigned int n)
{
	return !read(base + n * sizeof(rec), (uint32_t)&rec, sizeof(rec)) &&
	       !memcmp(rec.magic, "MXPT", 4) && !memcmp(rec.tail + 1, "TPXM", 4);
}

static uint32_t table(reader read)
{
	static const uint32_t places[] = { SOC_MXP_PLACES };
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(places); i++)
		if (record(read, places[i], 0) && record(read, places[i], MXP_MAX - 1))
			return places[i];
	print("no partition table\r\n");
	return 0;
}

static int named(reader read, uint32_t base, const char *name)
{
	unsigned int i, n;

	for (i = 0; i < MXP_MAX; i++) {
		if (!record(read, base, i))
			continue;
		if (rec.type == TYPE_FREE)
			break;
		for (n = 0; n < sizeof(rec.name) - 1 && name[n] && rec.name[n] == name[n]; n++)
			;
		if (rec.name[n] == name[n] && !(rec.at >> 32) && !(rec.size >> 32))
			return 1;
	}
	return 0;
}

int parts_mxp_find(reader read, struct extent *e, int copy)
{
	static uint32_t base;
	static uint8_t looked;
	const char *name = e->name;

	if (!looked) {
		looked = 1;
		base = table(read);
	}
#ifdef SOC_MXP_BACKUP
	if (!base && copy >= 0) {
		e->copy = copy;
		e->at = SOC_NOR_UBOOT2;
		return 0;
	}
	e->backup = !CFG_CHAIN_CUST && (!base || named(read, base, SOC_MXP_BACKUP));
	if (copy > 0)
		name = SOC_MXP_BACKUP;
#else
	if (copy >= 0)
		return -1;
#endif
	if (!base)
		return 1;
	if (!named(read, base, name)) {
		print("not in the partition table\r\n");
		return copy < 0 ? 1 : -1;
	}
	e->at = rec.at;
	if (rec.size)
		e->size = rec.size;
	e->copy = copy > 0;
	return 0;
}

#endif

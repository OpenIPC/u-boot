/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "soc_priv.h"
#include "../../../xz/xz_config.h"

#define OPTEE_MAGIC	0x4554504F
#define OPTEE_HDR	0x20
#define OPTEE_ROOM	0x100000
#define OPTEE_RESERVED	0x800000
#define UIMAGE_MAGIC	0x27051956
#define UIMAGE_COMP	31
#define SBOT_TAIL	0x20
#define ABOVE_UBOOT	0x24000000u

#define SECURE_FUSED	0x0200
#define CLIENTS		0x11DE
#define TZ_MAIN		0x1618
#define TZ_MAIN_COMMIT	0x79
#define SLOT_MARK	0x0010
#define SLOT_LEVEL	0x000F

struct optee {
	uint32_t magic, version, size, load_high, load, usage, paged[2];
};

struct slots {
	uint32_t unlock;
	uint16_t bank;
};

static const struct slots slots[] = {
	{ REG(0x1650, 0x6B), 0x161D },
	{ REG(0x1651, 0x6B), 0x161E },
	{ REG(0x1652, 0x6B), 0x161A },
	{ REG(0x1610, 0x3D), 0x1619 },
};

/* one bit for each device */
static const struct {
	uint16_t bank;
	uint8_t bits;
} devices[] = {
	{ 0x11FF, 215 }, { 0x1679, 2 }, { 0x1671, 20 }, { 0x1202, 8 },
};

/* what each slot group is set to after the pass over all of them */
static const struct {
	uint8_t group, slot, clear, level;
} levels[] = {
	{ 3, 2, 0, 0xF }, { 1, 4, 0, 0xE }, { 1, 8, SLOT_MARK, 0 }, { 1, 8, 0, 0xD },
};

static void slot_change(unsigned int group, unsigned int n, uint16_t clear, uint16_t set)
{
	const struct slots *s = &slots[group];
	uint16_t lock = s->unlock == REG(0x1610, 0x3D) ? 1 : 0x200, was = r16(s->unlock) & lock;

	rmw16(s->unlock, lock, lock);
	rmw16(REG(s->bank, n), clear, set);
	rmw16(REG(s->bank, 0x20), 0, 1);
	rmw16(s->unlock, lock, was);
}

static void slots_mark(unsigned int half)
{
	unsigned int group, n;

	for (group = 0; group < 3; group++)
		for (n = 0; n < 16; n++)
			slot_change(group, half + n, 0, SLOT_MARK);
	slot_change(3, half + 1, 0, SLOT_MARK);
	slot_change(3, half + 2, 0, SLOT_MARK);
}

static void clients(uint16_t clear, uint16_t set)
{
	rmw16(REG(CLIENTS, 0x30), clear, set);
	rmw16(REG(CLIENTS, 0x31), 0, 1);
}

static uint16_t clients_next(void)
{
	return r16(REG(CLIENTS, 0x30)) >> 2 & 0xC0;
}

static void tz_main(unsigned int reg, uint16_t v)
{
	w16(REG(TZ_MAIN, reg), v);
	rmw16(REG(TZ_MAIN, TZ_MAIN_COMMIT), 0, 1);
}

static void devices_secure(int on)
{
	unsigned int i, n;

	for (i = 0; i < ARRAY_SIZE(devices); i++)
		for (n = 0; n < devices[i].bits; n++)
			rmw16(REG(devices[i].bank, n >> 4), 1u << (n & 15), on ? 1u << (n & 15) : 0);
}

/* all of the DRAM and every device to the normal world */
static void open_up(uint32_t dram_size)
{
	w16(REG(TZ_MAIN, 0x01), (dram_size - 1) >> 12);
	rmw16(REG(TZ_MAIN, 0x22), 0xFF00, (dram_size - 1) >> 20 & 0xFF00);
	rmw16(REG(TZ_MAIN, TZ_MAIN_COMMIT), 0, 1);
	slots_mark(0x10);
	slots_mark(0);
	tz_main(0x46, 0);
	tz_main(0x35, 0);
	devices_secure(0);
}

static void fence(uint32_t base)
{
	uint32_t from = base - 0x20000000, last = from + OPTEE_RESERVED - 1;
	unsigned int i;

	clients(0xC1, clients_next());
	for (i = 0; i < 4; i++)
		w16(REG(CLIENTS, 0x38 + i), 0);
	rmw16(REG(CLIENTS, 0x31), 0, 1);
	clients(0xF0C0, clients_next());
	clients(0, 0x0CC0);

	devices_secure(1);
	rmw16(REG(0x11FF, 1), 0x0100, 0);
	rmw16(REG(0x11FF, 3), 0x0800, 0);

	slots_mark(0x10);
	slots_mark(0);
	for (i = 0; i < ARRAY_SIZE(levels); i++) {
		uint16_t clear = levels[i].clear ? levels[i].clear : SLOT_LEVEL;

		slot_change(levels[i].group, levels[i].slot + 0x10, clear, levels[i].level);
		slot_change(levels[i].group, levels[i].slot, clear, levels[i].level);
	}

	tz_main(0x46, 0xC001);
	tz_main(0x35, 0xC001);
	tz_main(0x68, 0xC001);
	tz_main(0x57, 0x8001);
	w16(REG(TZ_MAIN, 0x02), from >> 12);
	w16(REG(TZ_MAIN, 0x03), last >> 12);
	tz_main(0x23, (last >> 20 & 0xFF00) | from >> 28);
	tz_main(0x69, 0xE001);
	tz_main(0x58, 0xE001);
	rmw16(REG(TZ_MAIN, 0x33), 0, 1);
	rmw16(REG(TZ_MAIN, 0x34), 0, 1);
	rmw16(REG(TZ_MAIN, TZ_MAIN_COMMIT), 0, 1);
}

static const char *unwrap(const uint8_t *hdr, uint32_t room, uint32_t *size)
{
	*size = get_be32(hdr + 12);
	if (get_be32(hdr) != UIMAGE_MAGIC)
		return "no OP-TEE image";
	if (hdr[UIMAGE_COMP] || room < UIMAGE_HDR || *size > room - UIMAGE_HDR)
		return "bad OP-TEE image";
	return 0;
}

static const char *place(uint32_t at, uint32_t len, uint32_t dram_size, uint32_t *entry)
{
	const struct optee *o = (const struct optee *)at;
	uint32_t end = 0x20000000 + dram_size;

	if (len < OPTEE_HDR || o->magic != OPTEE_MAGIC || o->size > len - OPTEE_HDR)
		return "bad OP-TEE image";
	if (o->load_high || o->load < ABOVE_UBOOT || o->load & 0xFFF || o->load >= end ||
	    end - o->load < OPTEE_ROOM)
		return "no DRAM where OP-TEE belongs";
	*entry = o->load;
	memcpy((void *)*entry, (const void *)(at + OPTEE_HDR), o->size);
	return 0;
}

const char *optee_load(const struct store *from, uint32_t dram_size, uint32_t *entry)
{
	struct extent e = { .name = "OPTEE", .size = OPTEE_ROOM };
	uint32_t at = HEAP_ADDR, len;
	const char *why;

	if (from->init && from->init())
		return "no OP-TEE, the boot device does not answer";
	if (!from->find || from->find(&e, -1))
		return "no OP-TEE partition";
	len = e.size > HEAP_SIZE ? HEAP_SIZE : e.size;
	if (from->read(&e, 0, at, len))
		return "OP-TEE does not read";
	if (auth_wanted()) {
#if CFG_AUTH
		uint32_t size, tail = SOC_AUTH_SIG + SBOT_TAIL;

		why = unwrap((const uint8_t *)at, len, &size);
		if (why)
			return why;
		if (memcmp((const char *)at + 32, "sbot", 4) || size <= tail)
			return "OP-TEE is not signed";
		at += UIMAGE_HDR;
		len = size - tail;
		if (auth_check(at, len, auth_own_key()))
			return "OP-TEE signature";
#else
		return "OP-TEE is not checked in this build";
#endif
	}
	if (get_le32((const uint8_t *)at) != OPTEE_MAGIC) {
		uint32_t crc = get_be32((const uint8_t *)at + 24), size;

		why = unwrap((const uint8_t *)at, len, &size);
		if (why)
			return why;
		at += UIMAGE_HDR;
		len = size;
		if (xz_crc32((const uint8_t *)at, len, 0) != crc)
			return "bad OP-TEE data CRC";
	}
	why = place(at, len, dram_size, entry);
	if (!why && r16(REG(CORNER, 0x30)) & SECURE_FUSED) {
		open_up(dram_size);
		fence(*entry);
	}
	return why;
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "uart.h"
#include "soc_priv.h"
#include "../../../xz/xz_config.h"

#if CFG_FAST_BOOT

#define LINUX		1
#define RTOS		2

#define KEY_TICKS	(20 * TICKS_1MS)
#define ESCAPE_PAD	REG(0x103E, 0x51)
#define MACHINE		0x572
#define TAGS		DRAM_BASE
#define TAGS_BELOW	0x8000
#define CMDLINE_MAX	1024

#define LINUX_ADDR	0x20008000u
#define RTOS_ADDR	0x23408000u
#define PAYLOAD_ADDR	0x23A00000u
#define ENV_ADDR	0x23F00000u
#define LINUX_MAX	0x1800000
#define RTOS_MAX	0x500000
#define PAGE_TABLE	0x20004000u
#define SECT_NORMAL	0x00001C0Eu
#define SECT_DEVICE	0x00000C16u

#define ENV_SIZE	0x1000
#define ENV_MAX		0x10000
#define INITRD_SIZE	0x600000
/* OpenIPC's layout, for a table that ends with ENV */
#define KERNEL_AT	0x50000
#define KERNEL_SIZE	0x300000

#define UIMAGE_MAGIC	0x27051956
#define RTOS_MAGIC	0x5F4B5452
#define RTOS_HDR	0x30
#define COMP_NONE	0
#define COMP_XZ		3
#define COMP_LZ4	5
#define COMP_DEFLATE	9

#define ATAG_CORE	0x54410001
#define ATAG_CMDLINE	0x54410009

struct image {
	uint32_t hdr, size, at, to, crc;
	uint8_t comp;
};

static const char *env;
static uint32_t env_len;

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

static int find(const struct store *from, struct extent *e, const char *name)
{
	e->name = name;
	return from->find ? from->find(e, -1) : 1;
}

static const char *env_copy(const struct store *from, const char *name, uint32_t to,
			    uint32_t skip, uint32_t *len)
{
	struct extent e;
	uint32_t n;

	if (find(from, &e, name))
		return 0;
	n = e.size < ENV_MAX ? e.size : ENV_MAX;
	if (n < ENV_SIZE || from->read(&e, 0, to, n))
		return 0;
	miu_flush();
	for (;; n = ENV_SIZE) {
		if (xz_crc32((uint8_t *)to + skip, n - skip, 0) == *(uint32_t *)to) {
			*len = n - skip;
			return (const char *)to + skip;
		}
		if (n == ENV_SIZE)
			break;
	}
	print(name);
	print(": bad CRC\r\n");
	return 0;
}

static void env_load(const struct store *from)
{
	uint32_t skip = CFG_ENV_DUAL ? 5 : 4, len;
	const char *other;

	env = env_copy(from, "ENV", ENV_ADDR, skip, &env_len);
	if (!CFG_ENV_DUAL)
		return;
	other = env_copy(from, "ENV1", ENV_ADDR + ENV_MAX, skip, &len);
	if (other && (!env || (int8_t)(other[-1] - env[-1]) > 0)) {
		env = other;
		env_len = len;
	}
}

static const char *env_find(const char *name, uint32_t n)
{
	const char *p = env, *end = env + env_len;

	while (p && p < end && *p) {
		const char *v = p;

		while (p < end && *p)
			p++;
		if (p == end)
			break;
		if ((uint32_t)(p - v) > n && !memcmp(v, name, n) && v[n] == '=')
			return v + n + 1;
		p++;
	}
	return 0;
}

static uint32_t str_len(const char *s)
{
	uint32_t n = 0;

	while (s[n])
		n++;
	return n;
}

static const char *env_get(const char *name)
{
	return env_find(name, str_len(name));
}

static uint32_t env_hex(const char *name)
{
	const char *s = env_get(name);
	uint32_t v = 0;

	if (s && s[0] == '0' && (s[1] | 0x20) == 'x')
		s += 2;
	for (; s && *s; s++) {
		uint8_t c = *s | 0x20;

		if (*s >= '0' && *s <= '9')
			c -= '0';
		else if (c >= 'a' && c <= 'f')
			c -= 'a' - 10;
		else
			break;
		v = v << 4 | c;
	}
	return v;
}

static int escape(void)
{
	const char *s;
	uint32_t start;
	uint8_t c;

	if (CFG_FAST_BOOT_ESCAPE == 2) {
		rmw16(ESCAPE_PAD, 0x000E, 0x000C);
		return r8(ESCAPE_PAD) & 1;
	}
	if (CFG_FAST_BOOT_ESCAPE == 3) {
		s = env_get("ota_upgrade_status");
		return s && *s != '0';
	}
	for (start = ticks(); ticks() - start < KEY_TICKS;) {
		if (!UART_RX_READY())
			continue;
		c = UART_RX();
		return c == '\n' || c == '\r' || c == 'u';
	}
	return 0;
}

static const char *header(const struct store *from, const struct extent *e, int what,
			  struct image *m)
{
	uint8_t *h = (uint8_t *)HEADER_ADDR;
	uint32_t crc;

	if (from->read(e, 0, HEADER_ADDR, UIMAGE_HDR))
		return "does not read";
	if (what == RTOS && get_le32(h + 0x20) == RTOS_MAGIC) {
		m->hdr = 0;
		m->size = RTOS_HDR + get_le32(h + 0x24);
		m->to = get_le32(h + 0x2C);
		m->at = 0;
		m->crc = 0;
		m->comp = COMP_NONE;
		return 0;
	}
	crc = get_be32(h + 4);
	memset(h + 4, 0, 4);
	if (get_be32(h) != UIMAGE_MAGIC || xz_crc32(h, UIMAGE_HDR, 0) != crc)
		return "has no image";
	m->hdr = UIMAGE_HDR;
	m->size = get_be32(h + 12);
	m->at = get_be32(h + 16);
	m->to = get_be32(h + 20);
	m->crc = get_be32(h + 24);
	m->comp = h[31];
	return 0;
}

static int inside(uint32_t a, uint32_t len, uint32_t dram_size)
{
	return a >= DRAM_BASE && len <= dram_size && a - DRAM_BASE <= dram_size - len;
}

static int apart(uint32_t a, uint32_t alen, uint32_t b, uint32_t blen)
{
	return a >= b + blen || b >= a + alen;
}

static int unpack(const struct image *m, uint32_t max)
{
	struct xz_buf b = {
		.in = (const uint8_t *)m->at + m->hdr, .in_size = m->size,
		.out = (uint8_t *)m->to, .out_size = max,
	};
	struct xz_dec *s;

	if (CFG_LZ4 && m->comp == COMP_LZ4)
		return lz4(b.in, m->size, b.out, max);
	if (CFG_INFLATE && m->comp == COMP_DEFLATE)
		return inflate(b.in, m->size, b.out, max);
	if (m->comp != COMP_XZ)
		return -1;
	heap_reset();
	xz_crc64_init();
	s = xz_dec_init(XZ_SINGLE, 0);
	return s && xz_dec_run(s, &b) == XZ_STREAM_END ? (int)b.out_pos : -1;
}

static const char *load(const struct store *from, int what, uint32_t dram_size,
			uint32_t *entry)
{
	uint32_t max = what == RTOS ? RTOS_MAX : LINUX_MAX, len, base;
	struct extent e;
	struct image m;
	const char *why;
	int left;

	left = find(from, &e, what == RTOS ? "RTOS" : "KERNEL");
	if (left < 0 && what == LINUX) {
		e.at = KERNEL_AT;
		e.size = KERNEL_SIZE;
	} else if (left) {
		return "is not in the partition table";
	}
	why = header(from, &e, what, &m);
	if (why)
		return why;
	base = what == RTOS ? env_hex("rtos_base") : 0;
	if (base)
		m.to = base;
	if (!m.to)
		m.to = what == RTOS ? RTOS_ADDR : LINUX_ADDR;
	len = m.hdr + m.size;
	if (auth_wanted())
		len = signed_len(len) + AUTH_SIG;
	if (m.comp == COMP_NONE) {
		m.at = m.to - m.hdr;
		max = m.size;
	} else if (what == RTOS && m.at) {
		m.at -= m.hdr;
	} else {
		m.at = PAYLOAD_ADDR;
	}
	if (!m.size || m.size > e.size || !inside(m.at, len, dram_size) ||
	    m.to < DRAM_BASE + TAGS_BELOW)
		return "has a bad size or address";
	if (max > DRAM_BASE + dram_size - m.to)
		max = DRAM_BASE + dram_size - m.to;
	if (!inside(m.to, max, dram_size) || !apart(m.to, max, ENV_ADDR, 2 * ENV_MAX) ||
	    !apart(m.at, len, ENV_ADDR, 2 * ENV_MAX) ||
	    (m.comp != COMP_NONE && (!apart(m.at, len, m.to, max) ||
				     !apart(m.at, len, HEAP_ADDR, HEAP_SIZE) ||
				     !apart(m.to, max, HEAP_ADDR, HEAP_SIZE))))
		return "overlaps with what loads it";
	if (from->read(&e, 0, m.at, len))
		return "does not read";
	miu_flush();
#if CFG_AUTH
	if (auth_wanted() && auth_check(m.at, signed_len(m.hdr + m.size), auth_own_key()))
		return "has a bad signature";
#endif
	map(dram_size);
	mmu_on(PAGE_TABLE);
	if (m.hdr == UIMAGE_HDR && xz_crc32((uint8_t *)m.at + m.hdr, m.size, 0) != m.crc)
		why = "has a bad CRC";
	else if (m.comp != COMP_NONE && unpack(&m, max) <= 0)
		why = "does not unpack";
	mmu_off();
	miu_flush();
	*entry = m.to;
	return why;
}

static const char *initrd_load(const struct store *from, uint32_t dram_size)
{
	uint32_t to = env_hex("initrd_high"), len = env_hex("initrd_size");
	struct extent e;

	if (!to)
		return 0;
	if (!len)
		len = INITRD_SIZE;
	if (find(from, &e, "rootfs"))
		return "is not in the partition table";
	if (len > e.size)
		len = e.size;
	if (!inside(to, len, dram_size) || to < DRAM_BASE + 0x100000 ||
	    !apart(to, len, ENV_ADDR, 2 * ENV_MAX))
		return "has a bad size or address";
	return from->read(&e, 0, to, len) ? "does not read" : 0;
}

static uint32_t expand(char *to, const char *s, uint32_t max)
{
	uint32_t n = 0, len;
	const char *v;

	while (*s == ' ')
		s++;
	while (*s && n < max) {
		if (s[0] == '\\' && s[1] == '$')
			s++;
		if (s[0] != '$' || s[1] != '{') {
			to[n++] = *s++;
			continue;
		}
		s += 2;
		for (len = 0; s[len] && s[len] != '}'; len++)
			;
		v = env_find(s, len);
		while (v && *v && n < max)
			to[n++] = *v++;
		s += len + !!s[len];
	}
	to[n] = 0;
	return n;
}

static void tags_write(uint32_t at, const char *args)
{
	uint32_t *t = (uint32_t *)at, n;

	memset(t, 0, 7 * 4);
	t[0] = 5;
	t[1] = ATAG_CORE;
	t += 5;
	n = args ? expand((char *)(t + 2), args, CMDLINE_MAX - 1) : 0;
	if (n) {
		t[0] = (n + 0xD) >> 2;
		t[1] = ATAG_CMDLINE;
		t += t[0];
	}
	t[0] = 0;
	t[1] = 0;
}

void fast_boot(const struct store *from, uint32_t dram_size)
{
	const char *const system = CFG_FAST_BOOT == RTOS ? "RTOS" : "KERNEL";
	const char *name = system, *why;
	uint32_t entry = 0, tags;

	if (from->init && from->init())
		return;
	if (CFG_FAST_BOOT_ESCAPE != 3 && escape())
		return;
	env_load(from);
	if (CFG_FAST_BOOT_ESCAPE == 3 && escape())
		return;
	stamp(0, "C_RD+");
	why = load(from, CFG_FAST_BOOT, dram_size, &entry);
	if (!why && CFG_FAST_BOOT == LINUX) {
		name = "rootfs";
		why = initrd_load(from, dram_size);
	}
	stamp(0, "C_RD-");
	if (why) {
		print(name);
		print(" ");
		print(why);
		print(", going on to U-Boot\r\n");
		return;
	}
	tags = CFG_FAST_BOOT == RTOS ? entry - TAGS_BELOW : TAGS;
	tags_write(tags, env_get(CFG_FAST_BOOT == RTOS ? "bootargs_rtos" : "bootargs"));
	miu_flush();
	print("starting ");
	print(system);
	print("\r\n");
	uart_drain();
	stamp(0, "JMP+");
	jump_linux(entry, MACHINE, tags);
}

#endif

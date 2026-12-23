/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "soc_priv.h"
#include "../infinity6c/fastboot.c"

#if CFG_FAST_BOOT
#if CFG_OPTEE
#error "FAST_BOOT does not start OP-TEE"
#endif

#define KEY_STEP	(20 * TICKS_1MS)
#define KEY_STEPS	50
#define START_PIN	REG(0x103E, 0x08)

/* tags, the monitor, the page table */
#define LOW_END		0x20008000u
#define BUFFERS		PAYLOAD_ADDR
#define BUFFERS_END	(ENV_ADDR + 2 * ENV_MAX)
#define TAGS_DRAFT	0x20003000u
#define CMDLINE_ROOM	950
#define CMDLINE_AT	0x1C
#define TAGS_ROOM	(CMDLINE_AT + CMDLINE_MAX + 12)

#define START_HIGH	REG(CPU_WAKE, 0x13)
#define START_LOW	REG(CPU_WAKE, 0x14)
#define CPU_FLAGS	REG(CPU_WAKE, 0x15)
#define FLASH_FREE	0x0001
#define SECOND_GO	0x0004
#define SECOND_NORMAL	0x0008
#define SMP_TIMEOUT	(10 * TICKS_1MS)

struct range {
	uint32_t at, end;
};

static struct range taken[8];
static unsigned int ranges;
static const struct store *boot_from;
static uint32_t dram_end;

static void take(uint32_t at, uint32_t end)
{
	taken[ranges].at = at;
	taken[ranges++].end = end;
}

static uint32_t room(uint32_t at)
{
	uint32_t end = dram_end;
	unsigned int i;

	if (at < DRAM_BASE || at >= dram_end)
		return 0;
	for (i = 0; i < ranges; i++) {
		if (at >= taken[i].at && at < taken[i].end)
			return 0;
		if (at < taken[i].at && taken[i].at < end)
			end = taken[i].at;
	}
	return end - at;
}

static uint32_t dec(const char *s)
{
	uint32_t v = 0;

	for (; *s >= '0' && *s <= '9'; s++)
		v = v * 10 + *s - '0';
	return v;
}

/* name=value among the words of a command line */
static const char *word(const char *s, const char *name)
{
	uint32_t n = str_len(name);

	while (s && *s) {
		if (!memcmp(s, name, n) && s[n] == '=')
			return s + n + 1;
		while (*s && *s != ' ')
			s++;
		while (*s == ' ')
			s++;
	}
	return 0;
}

static uint32_t word_hex(const char *s, const char *name)
{
	uint32_t v = 0;
	uint8_t c;

	s = word(s, name);
	if (s && s[0] == '0' && (s[1] | 0x20) == 'x')
		s += 2;
	for (; s && *s && *s != ' '; s++) {
		c = *s | 0x20;
		if (*s >= '0' && *s <= '9')
			c -= '0';
		else if (c >= 'a' && c <= 'f')
			c -= 'a' - 10;
		else
			return 0;
		v = v << 4 | c;
	}
	return v;
}

/* a key within the seconds of bootdelay, 20 ms without them, or the pin */
static int stay(void)
{
	const char *s = env_get("bootdelay");
	uint32_t n = s ? dec(s) * KEY_STEPS : 0, start;

	if (CFG_FAST_BOOT_ESCAPE == 2) {
		rmw16(START_PIN, 0x000E, 0x000C);
		return !(r8(START_PIN) & 1);
	}
	if (!n)
		n = 1;
	while (n--)
		for (start = ticks(); ticks() - start < KEY_STEP;)
			if (UART_RX_READY()) {
				uint8_t c = UART_RX();

				return c == '\n' || c == '\r' || c == 'u';
			}
	return 0;
}

/* an image goes to its load address */
static const char *place(const char *name, uint32_t *entry)
{
	uint32_t to, max, len;
	struct extent e;
	struct image m;
	const char *why;
	int n;

	if (find(boot_from, &e, name))
		return "is not in the partition table";
	why = header(boot_from, &e, RTOS, &m);
	if (why)
		return why;
	to = m.hdr ? m.at : m.to;
	*entry = m.to;
	max = room(to);
	if (m.comp == COMP_NONE) {
		if (!m.size || m.size > max || m.size > e.size - m.hdr)
			return "has a bad size or address";
		if (boot_from->read(&e, m.hdr, to, m.size))
			return "does not read";
		n = m.size;
	} else {
		if (!max || m.size > e.size - m.hdr || m.size > ENV_ADDR - PAYLOAD_ADDR - m.hdr)
			return "has a bad size or address";
		if (boot_from->read(&e, 0, PAYLOAD_ADDR, m.hdr + m.size))
			return "does not read";
		n = 0;
	}
	miu_flush();
	map(dram_end - DRAM_BASE);
	mmu_on(PAGE_TABLE);
	len = m.size;
	if (m.hdr && xz_crc32((uint8_t *)(n ? to : PAYLOAD_ADDR + m.hdr), len, 0) != m.crc) {
		why = "has a bad CRC";
	} else if (!n) {
		m.at = PAYLOAD_ADDR;
		m.to = to;
		n = unpack(&m, max);
		if (n <= 0)
			why = "does not unpack";
	}
	mmu_off();
	miu_flush();
	if (why)
		return why;
	if (*entry - to >= (uint32_t)n)
		*entry = to;
	take(to, to + n);
	return 0;
}

static int flags_become(uint16_t bits, uint16_t want, uint32_t limit)
{
	uint32_t start = ticks();

	while ((r16(CPU_FLAGS) & bits) != want)
		if (limit && ticks() - start > limit)
			return 0;
	return 1;
}

/* the second core clears its flags when it is ready for them */
static void second_start(uint32_t entry)
{
	uint32_t start = monitor_install(0, 0);

	rmw16(CPU_FLAGS, FLASH_FREE | SECOND_GO, SECOND_NORMAL);
	smp_release(start);
	if (!flags_become(SECOND_NORMAL, 0, SMP_TIMEOUT))
		print("no answer from the second core\r\n");
	w16(START_LOW, entry);
	w16(START_HIGH, entry >> 16);
	rmw16(CPU_FLAGS, SECOND_NORMAL, SECOND_GO);
	asm volatile("dsb; sev");
}

static int failed(const char *name, const char *why)
{
	print(name);
	print(" ");
	print(why);
	print("\r\n");
	return 0;
}

/* the RTOS can have a file system or data of its own, where its arguments say */
static void rtos_data(const char *args)
{
	uint32_t to = word_hex(args, "rtosrd_addr"), len = word_hex(args, "rtosrd_size"), entry;
	struct extent e;

	if (!to || !len || find(boot_from, &e, "MISC_RTOS"))
		return;
	if (boot_from->read(&e, 0, HEADER_ADDR, UIMAGE_HDR)) {
		failed(e.name, "does not read");
	} else if (get_be32((uint8_t *)HEADER_ADDR) == UIMAGE_MAGIC) {
		const char *why = place("MISC_RTOS", &entry);

		if (why)
			failed(e.name, why);
	} else if (len > e.size || len > room(to)) {
		failed(e.name, "has a bad size or address");
	} else if (boot_from->read(&e, 0, to, len)) {
		failed(e.name, "does not read");
	} else {
		take(to, to + len);
	}
}

/* what does not fit under the monitor is cut off, as in the vendor's loader */
static void linux_tags(void)
{
	uint32_t *t = (uint32_t *)TAGS_DRAFT, n;
	char *line = (char *)TAGS_DRAFT + CMDLINE_AT;

	tags_write(TAGS_DRAFT, env_get("bootargs"));
	n = t[6] == ATAG_CMDLINE ? str_len(line) : 0;
	if (n > CMDLINE_ROOM) {
		n = CMDLINE_ROOM;
		t[5] = (n + 0xD) >> 2;
		memset(line + n, 0, 12);
	}
	memcpy((void *)TAGS, t, (CMDLINE_AT + n + 12) & ~3u);
}

int systems_load(const struct store *from, uint32_t dram_size, struct system *first)
{
	uint32_t rtos = 0, unused;
	int second = 0;
	const char *args, *s, *why;

	if (from->init && from->init())
		return 0;
	env_load(from);
	if (stay())
		return 0;
	boot_from = from;
	dram_end = DRAM_BASE + dram_size;
	ranges = 0;
	take(DRAM_BASE, LOW_END);
	take(BUFFERS, BUFFERS_END);
	take(HEAP_ADDR, HEAP_ADDR + HEAP_SIZE);
	if (CFG_FAST_BOOT != LINUX) {
		args = env_get("bootargs_rtos");
		why = place("RTOS", &rtos);
		if (!why && room(rtos - TAGS_BELOW) < TAGS_ROOM)
			why = "has no room for its tags";
		if (why)
			return failed("RTOS", why);
		tags_write(rtos - TAGS_BELOW, args);
		take(rtos - TAGS_BELOW, rtos);
		rtos_data(args);
		s = word(args, "rtos_master");
		second = CFG_FAST_BOOT != RTOS && !(s && *s == '0');
		miu_flush();
		if (second)
			second_start(rtos);
		first->second = second;
		if (second && CFG_RTOS_WAIT)
			flags_become(FLASH_FREE, FLASH_FREE, 0);
	}
	if (CFG_FAST_BOOT != RTOS) {
		why = place("KERNEL", &first->entry);
		if (why)
			return failed("KERNEL", why);
		why = place("RAMDISK", &unused);
		if (why)
			failed("RAMDISK", why);
		linux_tags();
		first->machine = MACHINE;
		first->tags = TAGS;
	}
	if (rtos && !second) {
		first->entry = rtos;
		first->normal = 0;
		first->machine = 0;
		first->tags = 0;
	}
	print("starting ");
	print(!rtos ? "Linux" : CFG_FAST_BOOT == RTOS ? "the RTOS" : "Linux and the RTOS");
	print("\r\n");
	return 1;
}

#endif

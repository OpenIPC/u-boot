/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "soc_priv.h"
#include "../../../xz/xz_config.h"

#define ENV_SIZE	0x1000
#define ENV_HEAD	5
#define ENV_LEN		(ENV_SIZE - ENV_HEAD)
#define ENV_NEW		0x23F00000u
#define ENV_COPY(n)	(ENV_NEW + ENV_SIZE * ((n) + 1))

#define SLOTS_MAX	4
#define PRIORITY	0x0F
#define TRIES		0x70
#define TRIES_ONE	0x10
#define SUCCESSFUL	0x80

struct env {
	uint32_t crc;
	uint8_t serial;
	char data[ENV_LEN];
};

_Static_assert(sizeof(struct env) == 0x1000, "environment");

static struct extent places[2];

static uint32_t len_of(const char *s)
{
	uint32_t n = 0;

	while (s[n])
		n++;
	return n;
}

static uint32_t env_crc(const struct env *e)
{
	return xz_crc32((const uint8_t *)e->data, ENV_LEN, 0);
}

/* the newer valid copy, or -1 */
static int env_load(const struct store *from)
{
	const struct env *a = (const struct env *)ENV_COPY(0);
	const struct env *b = (const struct env *)ENV_COPY(1);
	int good[2], i;

	places[0].name = "ENV";
	places[1].name = "ENV1";
	for (i = 0; i < 2; i++) {
		const struct env *e = (const struct env *)ENV_COPY(i);

		if (from->find(&places[i], -1) || places[i].size < ENV_SIZE)
			return -1;
		good[i] = !from->read(&places[i], 0, ENV_COPY(i), ENV_SIZE) &&
			  e->crc == env_crc(e);
	}
	if (good[0] && good[1]) {
		if ((a->serial == 0xFF && !b->serial) || (b->serial == 0xFF && !a->serial))
			return !b->serial;
		return b->serial > a->serial;
	}
	return good[0] ? 0 : good[1] ? 1 : -1;
}

static void env_save(int used, uint8_t serial)
{
	struct env *e = (struct env *)ENV_NEW;
	int i;

	e->serial = serial + 1;
	e->crc = env_crc(e);
	for (i = 1; i >= 0; i--) {
		const struct extent *to = &places[used ^ i];

		if (!nor_write(to->at, ENV_NEW, ENV_SIZE))
			return;
	}
	print("slots: the environment is not saved\r\n");
}

static char *env_find(const char *name)
{
	char *p = ((struct env *)ENV_NEW)->data, *end = p + ENV_LEN;
	uint32_t n = len_of(name);

	while (p < end && *p) {
		uint32_t len = 0;

		while (p + len < end && p[len])
			len++;
		if (p + len == end)
			break;
		if (len > n && p[n] == '=' && !memcmp(p, name, n))
			return p;
		p += len + 1;
	}
	return 0;
}

static const char *env_get(const char *name)
{
	const char *p = env_find(name);

	return p ? p + len_of(name) + 1 : 0;
}

static int env_set(const char *name, const char *value)
{
	char *data = ((struct env *)ENV_NEW)->data, *end = data + ENV_LEN, *p = env_find(name);
	uint32_t n = len_of(name), v = len_of(value), old;

	if (p) {
		old = len_of(p) + 1;
		memmove(p, p + old, end - p - old);
		memset(end - old, 0, old);
	}
	for (p = data; p < end && *p; p += len_of(p) + 1)
		;
	if (p + n + v + 3 > end)
		return -1;
	memcpy(p, name, n);
	p[n] = '=';
	memcpy(p + n + 1, value, v + 1);
	p[n + v + 2] = 0;
	return 0;
}

static int hex_digit(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	c |= 0x20;
	return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* "0x7f,0x7e": returns how many, 0 if it is not as slot_number says */
static unsigned int slots_parse(uint8_t *slots)
{
	const char *count = env_get("slot_number"), *s = env_get("slot_metadata");
	unsigned int n = 0;

	if (!count || !s)
		return 0;
	while (*s && n < SLOTS_MAX) {
		unsigned int v = 0, digits = 0;

		if (s[0] == '0' && (s[1] | 0x20) == 'x')
			s += 2;
		for (; hex_digit(*s) >= 0; s++, digits++)
			v = v << 4 | hex_digit(*s);
		if (!digits || v > 0xFF || (*s && *s != ','))
			return 0;
		slots[n++] = v;
		if (*s)
			s++;
	}
	return *s || n != (unsigned int)(*count - '0') ? 0 : n;
}

static int slots_best(const uint8_t *slots, unsigned int n)
{
	unsigned int i;
	int best = -1;

	for (i = 0; i < n; i++) {
		if (!(slots[i] & (TRIES | SUCCESSFUL)))
			continue;
		if (best < 0 || (slots[i] & PRIORITY) > (slots[best] & PRIORITY) ||
		    ((slots[i] & PRIORITY) == (slots[best] & PRIORITY) &&
		     (slots[i] & SUCCESSFUL) > (slots[best] & SUCCESSFUL)))
			best = i;
	}
	return best;
}

static int slots_save(const uint8_t *slots, unsigned int n, int best)
{
	static const char digits[] = "0123456789abcdef";
	char text[SLOTS_MAX * 5], digit[2] = { 0 }, *p = text;
	unsigned int i;

	for (i = 0; i < n; i++) {
		if (i)
			*p++ = ',';
		*p++ = '0';
		*p++ = 'x';
		if (slots[i] >> 4)
			*p++ = digits[slots[i] >> 4];
		*p++ = digits[slots[i] & 0xF];
	}
	*p = 0;
	digit[0] = '0' + best;
	if (env_set("slot_select", digit))
		return -1;
	digit[0] = '0' + n;
	if (env_set("slot_number", digit))
		return -1;
	return env_set("slot_metadata", text);
}

/* the choice is for U-Boot and Linux, which find it in the environment */
void slots_select(const struct store *from)
{
	uint8_t slots[SLOTS_MAX];
	const char *was;
	unsigned int n;
	int used, best, changed = 0;
	uint8_t serial;

	if (from->init() || (used = env_load(from)) < 0) {
		print("slots: no environment\r\n");
		return;
	}
	memcpy((void *)ENV_NEW, (const void *)ENV_COPY(used), ENV_SIZE);
	serial = ((struct env *)ENV_NEW)->serial;
	n = slots_parse(slots);
	was = n ? env_get("slot_select") : 0;
	if (!n) {
		slots[0] = 0x7F;
		slots[1] = 0x7E;
		n = 2;
		changed = 1;
	}
	best = slots_best(slots, n);
	if (best < 0) {
		print("slots: none can start\r\n");
		return;
	}
	if (!(slots[best] & SUCCESSFUL)) {
		slots[best] -= TRIES_ONE;
		changed = 1;
	}
	print("slot ");
	putch('0' + best);
	print("\r\n");
	if (!was || *was != '0' + best)
		changed = 1;
	if (!changed)
		return;
	if (slots_save(slots, n, best))
		print("slots: the environment is full\r\n");
	else
		env_save(used, serial);
}

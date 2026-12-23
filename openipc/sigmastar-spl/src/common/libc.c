/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "../../xz/xz_config.h"

static uint32_t heap_used;

void *heap_alloc(size_t size)
{
	uint32_t at = heap_used;

	size = (size + 7) & ~7u;
	if (size > HEAP_SIZE - at)
		return 0;
	heap_used += size;
	return (void *)(HEAP_ADDR + at);
}

void *memcpy(void *d, const void *s, size_t n)
{
	uint8_t *to = d;
	const uint8_t *from = s;

	while (n--)
		*to++ = *from++;
	return d;
}

void *memmove(void *d, const void *s, size_t n)
{
	uint8_t *to = d;
	const uint8_t *from = s;

	if (to <= from)
		return memcpy(d, s, n);
	while (n--)
		to[n] = from[n];
	return d;
}

void *memset(void *d, int c, size_t n)
{
	uint8_t *to = d;

	while (n--)
		*to++ = c;
	return d;
}

int memcmp(const void *a, const void *b, size_t n)
{
	const uint8_t *x = a, *y = b;

	for (; n--; x++, y++)
		if (*x != *y)
			return *x - *y;
	return 0;
}

void heap_reset(void)
{
	heap_used = 0;
}

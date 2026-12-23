/* SPDX-License-Identifier: 0BSD */
#ifndef XZ_CONFIG_H
#define XZ_CONFIG_H

#define XZ_DEC_SINGLE
#define XZ_USE_CRC64

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "xz.h"

void *heap_alloc(size_t size);
void *memcpy(void *d, const void *s, size_t n);
void *memmove(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
int memcmp(const void *a, const void *b, size_t n);

#define kmalloc(size, flags)	heap_alloc(size)
#define kfree(ptr)		((void)(ptr))
#define vmalloc(size)		heap_alloc(size)
#define vfree(ptr)		((void)(ptr))

#define memeq(a, b, size)	(memcmp(a, b, size) == 0)
#define memzero(buf, size)	memset(buf, 0, size)

#define min(x, y)		((x) < (y) ? (x) : (y))
#define min_t(type, x, y)	min((type)(x), (type)(y))
#define fallthrough		__attribute__((__fallthrough__))
#define __always_inline		inline __attribute__((__always_inline__))

static inline uint32_t get_unaligned_le32(const uint8_t *p)
{
	return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline uint32_t get_unaligned_be32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

#define get_le32		get_unaligned_le32
#define get_be32		get_unaligned_be32

#endif

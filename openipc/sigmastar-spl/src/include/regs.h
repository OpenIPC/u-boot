/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef REGS_H
#define REGS_H

#include <stdint.h>
#include "soc.h"

#define REG(bank, n)	(0x1F000000u + ((uint32_t)(bank) << 9) + ((n) << 2))

static inline void w16(uint32_t a, uint16_t v)
{
	*(volatile uint16_t *)a = v;
}

static inline uint16_t r16(uint32_t a)
{
	return *(volatile uint16_t *)a;
}

static inline void w8(uint32_t a, uint8_t v)
{
	*(volatile uint8_t *)a = v;
}

static inline uint8_t r8(uint32_t a)
{
	return *(volatile uint8_t *)a;
}

static inline void w8x2(uint32_t a, uint16_t v)
{
	w8(a, v);
	w8(a + 1, v >> 8);
}

static inline void rmw16(uint32_t a, uint16_t clr, uint16_t set)
{
	w16(a, (r16(a) & ~clr) | set);
}

static inline void rmw8(uint32_t a, uint8_t clr, uint8_t set)
{
	w8(a, (r8(a) & ~clr) | set);
}

#endif

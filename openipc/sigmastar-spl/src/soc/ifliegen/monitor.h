/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MONITOR_H
#define MONITOR_H

#include <stdint.h>

#include "ipl.h"
#include "regs.h"
#include "soc.h"

#define SRAM		0xA0000000u
#define DRAM		0x20000000u

#pragma GCC visibility push(hidden)

static inline void w32(uint32_t a, uint32_t v)
{
	*(volatile uint32_t *)a = v;
}

static inline uint32_t timer(void)
{
	uint32_t lo, hi;

	asm volatile("isb; mrrc p15, 0, %0, %1, c14" : "=r" (lo), "=r" (hi));
	return lo;
}

void wait_us(uint32_t us);
void otp_call(uint32_t op, uint32_t where, uint32_t v, uint32_t out);

#endif

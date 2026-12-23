/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"

#define GICD		0x16000000u
#define GICR(cpu)	(0x16040000u + 0x20000 * (cpu))
#define GICR_SGI(cpu)	(GICR(cpu) + 0x10000)

#define GICD_CTLR	0x0000
#define GICD_TYPER	0x0004
#define GICD_IGROUPR	0x0080
#define GICD_ARE	0x30
#define GICD_ENABLE	0x07
#define GICD_RWP	(1u << 31)

#define GICR_CTLR	0x0000
#define GICR_WAKER	0x0014
#define GICR_ICENABLER	0x0180

static void w32(uint32_t a, uint32_t v)
{
	*(volatile uint32_t *)a = v;
}

static uint32_t r32(uint32_t a)
{
	return *(volatile uint32_t *)a;
}

static void dist_wait(void)
{
	while (r32(GICD + GICD_CTLR) & GICD_RWP)
		;
}

void gic_init(void)
{
	uint32_t n, lines;

	w32(GICD + GICD_CTLR, r32(GICD + GICD_CTLR) & ~GICD_ENABLE);
	dist_wait();
	w32(GICD + GICD_CTLR, r32(GICD + GICD_CTLR) | GICD_ARE);
	dist_wait();
	lines = ((r32(GICD + GICD_TYPER) & 0x1F) + 1) << 5;
	for (n = 32; n < lines; n += 32)
		w32(GICD + GICD_IGROUPR + (n >> 3), ~0u);
	w32(GICD + GICD_CTLR, r32(GICD + GICD_CTLR) | GICD_ENABLE);
	dist_wait();
	for (n = 0; n < 2; n++) {
		w32(GICR_SGI(n) + GICR_ICENABLER, ~0u);
		while (r32(GICR(n) + GICR_CTLR) & 8)
			;
		w32(GICR_SGI(n) + GICD_IGROUPR, ~0u);
	}
	w32(GICR(0) + GICR_WAKER, r32(GICR(0) + GICR_WAKER) & ~2u);
	while (r32(GICR(0) + GICR_WAKER) & 4)
		;
}

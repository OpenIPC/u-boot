/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"

#define GICD		0x16000000u
#define GICR		0x16040000u
#define GICR_SGI	(GICR + 0x10000)

#define GICD_CTLR	0x0000
#define GICD_TYPER	0x0004
#define GICD_IGROUPR	0x0080
#define GICD_IPRIORITYR	0x0400
#define GICD_ICFGR	0x0C00
#define GICD_ARE	0x30
#define GICD_ENABLE	0x07
#define GICD_RWP	(1u << 31)

#define GICR_CTLR	0x0000
#define GICR_IIDR	0x0004
#define GICR_WAKER	0x0014
#define GICR_PWRR	0x0024
#define GICR_ISENABLER	0x0100
#define GICR_ICENABLER	0x0180

#define PRIO_LOWEST_NS	0x80808080u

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

static void dist_init(void)
{
	uint32_t n, lines;

	w32(GICD + GICD_CTLR, r32(GICD + GICD_CTLR) & ~GICD_ENABLE);
	dist_wait();
	w32(GICD + GICD_CTLR, r32(GICD + GICD_CTLR) | GICD_ARE);
	dist_wait();
	lines = ((r32(GICD + GICD_TYPER) & 0x1F) + 1) << 5;
	for (n = 32; n < lines; n += 32)
		w32(GICD + GICD_IGROUPR + (n >> 3), ~0u);
	for (n = 32; n < lines; n += 4)
		w32(GICD + GICD_IPRIORITYR + n, PRIO_LOWEST_NS);
	for (n = 32; n < lines; n += 16)
		w32(GICD + GICD_ICFGR + (n >> 2), 0);
	w32(GICD + GICD_CTLR, r32(GICD + GICD_CTLR) | GICD_ENABLE);
	dist_wait();
}

static void redist_power_on(void)
{
	uint32_t iidr = r32(GICR + GICR_IIDR), v;

	if ((iidr & 0xFE000FFF) != 0x0200043B &&
	    (iidr & 0xFF000FFF) != 0x0400043B)
		return;
	do {
		do {
			v = r32(GICR + GICR_PWRR);
		} while ((v >> 3 ^ v >> 2) & 1);
		w32(GICR + GICR_PWRR, 0);
	} while (r32(GICR + GICR_PWRR) & 1);
}

static void redist_init(void)
{
	uint32_t n;

	redist_power_on();
	w32(GICR_SGI + GICR_ICENABLER, ~0u);
	while (r32(GICR + GICR_CTLR) & 8)
		;
	w32(GICR_SGI + GICD_IGROUPR, ~0u);
	for (n = 0; n < 32; n += 4)
		w32(GICR_SGI + GICD_IPRIORITYR + n, PRIO_LOWEST_NS);
	w32(GICR_SGI + GICD_ICFGR + 4, 0);
	w32(GICR_SGI + GICR_ISENABLER, ~0u);
	w32(GICR + GICR_WAKER, r32(GICR + GICR_WAKER) & ~2u);
	while (r32(GICR + GICR_WAKER) & 4)
		;
}

void gic_init(void)
{
	dist_init();
	redist_init();
	gic_cpu_init();
}

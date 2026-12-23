/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"

#define GICR(cpu)	(0x16040000u + ((cpu) << 17))
#define GICR_SGI(cpu)	(GICR(cpu) + 0x10000)
#define GICR_CTLR	0x0000
#define GICR_WAKER	0x0014
#define GICR_IGROUPR	0x0080
#define GICR_ISENABLER	0x0100
#define GICR_ICENABLER	0x0180
#define GICR_PRIORITY	0x0400
#define GICR_ICFGR1	0x0C04

#define START_HIGH	REG(CPU_WAKE, 0x13)
#define START_LOW	REG(CPU_WAKE, 0x14)
#define START_FLAGS	REG(CPU_WAKE, 0x15)
#define START_MAGIC	REG(CPU_WAKE, 0x16)
#define MAGIC		0xBEEF

static void w32(uint32_t a, uint32_t v)
{
	*(volatile uint32_t *)a = v;
}

static uint32_t r32(uint32_t a)
{
	return *(volatile uint32_t *)a;
}

static void put(uint32_t a, uint16_t v)
{
	do
		w16(a, v);
	while (r16(a) != v);
}

/* the boot ROM holds the other CPU until it sees the magic number */
void smp_release(uint32_t start)
{
	put(START_LOW, start);
	put(START_HIGH, start >> 16);
	put(START_MAGIC, MAGIC);
	asm volatile("dsb; sev");
}

static void redist_init(unsigned int cpu)
{
	uint32_t n;

	w32(GICR_SGI(cpu) + GICR_ICENABLER, ~0u);
	while (r32(GICR(cpu) + GICR_CTLR) & 8)
		;
	w32(GICR_SGI(cpu) + GICR_IGROUPR, ~0u);
	for (n = 0; n < 32; n += 4)
		w32(GICR_SGI(cpu) + GICR_PRIORITY + n, 0x80808080);
	w32(GICR_SGI(cpu) + GICR_ICFGR1, 0);
	w32(GICR_SGI(cpu) + GICR_ISENABLER, ~0u);
	w32(GICR(cpu) + GICR_WAKER, r32(GICR(cpu) + GICR_WAKER) & ~2u);
	while (r32(GICR(cpu) + GICR_WAKER) & 4)
		;
}

/* two flag bits for each CPU: go, and the one Linux sets for the non-secure side */
uint64_t smp_wait(unsigned int cpu)
{
	uint16_t go = 1u << 2 * cpu, both = 3u << 2 * cpu, flags;

	redist_init(cpu);
	rmw16(START_FLAGS, both, 0);
	while (!((flags = r16(START_FLAGS)) & go))
		asm volatile("wfe");
	rmw16(START_FLAGS, both, 0);
	return (uint64_t)(flags & both & ~go) << 32 | r16(START_LOW) |
	       (uint32_t)r16(START_HIGH) << 16;
}

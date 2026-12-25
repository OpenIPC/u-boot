// SPDX-License-Identifier: GPL-2.0+
#include <common.h>
#include <cpu_func.h>
#include <asm/armv7.h>
#include <asm/cache.h>
#include <asm/global_data.h>
#include <asm/system.h>
#include <linux/sizes.h>

#define MIDR_PART(midr)	((midr) >> 4 & 0xFFF)
#define PART_CORTEX_A7	0xC07
#define ACTLR_SMP	BIT(6)
#define SECTIONS	(PGTABLE_SIZE / sizeof(u32))

DECLARE_GLOBAL_DATA_PTR;

void v7_flush_dcache_all(void);
void v7_invalidate_dcache_all(void);

static void cortex_a7_join_coherency(void)
{
	u32 midr, actlr;

	asm volatile("mrc p15, 0, %0, c0, c0, 0" : "=r" (midr));
	if (MIDR_PART(midr) != PART_CORTEX_A7)
		return;
	asm volatile("mrc p15, 0, %0, c1, c0, 1" : "=r" (actlr));
	if (actlr & ACTLR_SMP)
		return;
	asm volatile("mcr p15, 0, %0, c1, c0, 1" : : "r" (actlr | ACTLR_SMP));
	isb();
}

static void drop_translations(void)
{
	asm volatile("mcr p15, 0, %0, c8, c7, 0" : : "r" (0));
	asm volatile("mcr p15, 0, %0, c7, c5, 6" : : "r" (0));
	dsb();
	isb();
}

void bootm_dcache_on(void)
{
	u32 *table = (u32 *)gd->arch.tlb_addr;
	u32 first = gd->ram_base / SZ_1M;
	u32 end = DIV_ROUND_UP(gd->ram_top, SZ_1M);
	u32 i;

	if (get_cr() & (CR_M | CR_C))
		return;

	for (i = 0; i < SECTIONS; i++)
		table[i] = i * SZ_1M | TTB_SECT_AP |
			   (i >= first && i < end ? DCACHE_WRITEALLOC : DCACHE_OFF);
	dsb();

	cortex_a7_join_coherency();
	v7_invalidate_dcache_all();
	asm volatile("mcr p15, 0, %0, c2, c0, 2" : : "r" (0));
	asm volatile("mcr p15, 0, %0, c2, c0, 0" : :
		     "r" ((u32)table | TTBR0_RGN_WBWA | TTBR0_IRGN_WBWA));
	asm volatile("mcr p15, 0, %0, c3, c0, 0" : : "r" (1));
	drop_translations();
	set_cr(get_cr() | CR_M | CR_C);
}

void bootm_dcache_off(void)
{
	u32 cr = get_cr();

	if (!(cr & CR_C))
		return;

	v7_flush_dcache_all();
	set_cr(cr & ~(CR_M | CR_C));
	v7_flush_dcache_all();
	drop_translations();
	invalidate_icache_all();
}

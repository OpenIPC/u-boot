// SPDX-License-Identifier: GPL-2.0+
/*
 * The boot counter at the top of Linux's memory (the environment's osmem),
 * and ramoops below it where the kernel's tree has none, reserved in its
 * device tree.
 */

#include <common.h>
#include <bootcount.h>
#include <cpu_func.h>
#include <env.h>
#include <fdtdec.h>
#include <vsprintf.h>
#include <asm/cache.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <linux/libfdt.h>
#include <linux/sizes.h>

DECLARE_GLOBAL_DATA_PTR;

#define AX_RAMOOPS_SIZE		0x8000

/* The last page of Linux's memory */
static ulong ax_bootcount_word(void)
{
	const char *s = env_get("osmem");
	char *end;
	ulong mem = s ? ustrtoul(s, &end, 0) : 0;

	if (!mem || mem > gd->ram_size)
		mem = gd->ram_size;
	return CONFIG_SYS_SDRAM_BASE + mem - SZ_4K;
}

void bootcount_store(ulong a)
{
	ulong w = ax_bootcount_word();

	writel((CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000) | (a & 0xffff), w);
	flush_dcache_range(w & ~(ARCH_DMA_MINALIGN - 1),
			   (w & ~(ARCH_DMA_MINALIGN - 1)) + ARCH_DMA_MINALIGN);
}

ulong bootcount_load(void)
{
	u32 v = readl(ax_bootcount_word());

	if ((v & 0xffff0000) != (CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000))
		return 0;
	return v & 0xffff;
}

int ax_keep_fdt(void *blob)
{
	static const char *ramoops[] = { "ramoops" };
	struct fdt_memory r = { .start = ax_bootcount_word() - AX_RAMOOPS_SIZE };
	char path[48];
	int off;

	r.end = r.start + AX_RAMOOPS_SIZE - 1;
	/* The kernel's tree's ramoops (AX620E, AX620U), or one below the counter */
	off = fdt_node_offset_by_compatible(blob, -1, "ramoops");
	if (off < 0) {
		if (fdtdec_add_reserved_memory(blob, "ramoops", &r, ramoops, 1,
					       NULL, 0))
			return -1;
		snprintf(path, sizeof(path), "/reserved-memory/ramoops@%llx",
			 (unsigned long long)r.start);
		off = fdt_path_offset(blob, path);
	}
	if (off < 0 ||
	    fdt_setprop_u32(blob, off, "record-size", SZ_4K) ||
	    fdt_setprop_u32(blob, off, "console-size", SZ_4K) ||
	    fdt_setprop_u32(blob, off, "pmsg-size", SZ_4K))
		return -1;
	r.start = ax_bootcount_word();
	r.end = r.start + SZ_4K - 1;
	return fdtdec_add_reserved_memory(blob, "bootcount", &r, NULL, 0, NULL, 0);
}

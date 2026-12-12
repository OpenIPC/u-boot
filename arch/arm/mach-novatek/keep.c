// SPDX-License-Identifier: GPL-2.0+
/* The last 36 KiB of the DDR, past Linux and the media pool: ramoops, then the boot counter */

#include <common.h>
#include <bootcount.h>
#include <cpu_func.h>
#include <env.h>
#include <fdt_support.h>
#include <malloc.h>
#include <asm/cache.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <asm/arch/hardware.h>
#include <linux/libfdt.h>

DECLARE_GLOBAL_DATA_PTR;

phys_addr_t nvt_keep_base(void)
{
	return NVT_DDR_BASE + gd->ram_size - NVT_KEEP_SIZE;
}

/* Not where Linux's share (mem=) reaches */
static phys_addr_t nvt_keep(void)
{
	return nvt_osmem() <= gd->ram_size - NVT_KEEP_SIZE ? nvt_keep_base() : 0;
}

static ulong nvt_bootcount_word(void)
{
	phys_addr_t k = nvt_keep();

	return k ? (ulong)(k + NVT_KEEP_RAMOOPS_SIZE) : 0;
}

void bootcount_store(ulong a)
{
	ulong w = nvt_bootcount_word();

	if (!w)
		return;
	writel((CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000) | (a & 0xffff), w);
	flush_dcache_range(w & ~(ARCH_DMA_MINALIGN - 1),
			   (w & ~(ARCH_DMA_MINALIGN - 1)) + ARCH_DMA_MINALIGN);
}

ulong bootcount_load(void)
{
	ulong w = nvt_bootcount_word();
	u32 v;

	if (!w)
		return 0;
	v = readl(w);
	if ((v & 0xffff0000) != (CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000))
		return 0;
	return v & 0xffff;
}

/* The kernel's command line names both: /chosen/bootargs, once */
int nvt_keep_fdt(void *blob)
{
	phys_addr_t k = nvt_keep();
	const char *cur;
	char *args;
	int node, len, n, ret;

	if (!k)
		return 0;
	node = fdt_path_offset(blob, "/chosen");
	cur = node >= 0 ? fdt_getprop(blob, node, "bootargs", &len) : NULL;
	if (!cur || len <= 0 || strnlen(cur, len) != len - 1 ||
	    strstr(cur, "bootcount="))
		return 0;
	args = malloc(len + 96);
	if (!args)
		return -FDT_ERR_NOSPACE;
	n = snprintf(args, len + 96,
		     "%s bootcount=0x%llx ramoops.mem_address=0x%llx ramoops.mem_size=0x%x",
		     cur, (unsigned long long)k + NVT_KEEP_RAMOOPS_SIZE,
		     (unsigned long long)k, NVT_KEEP_RAMOOPS_SIZE);
	ret = n < len + 96 ? fdt_setprop_string(blob, node, "bootargs", args) : 0;
	free(args);
	return ret;
}

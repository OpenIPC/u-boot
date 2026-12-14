// SPDX-License-Identifier: GPL-2.0+
/* The last 36 KiB of the DDR, past Linux and the media pool: ramoops, then the boot counter */

#include <common.h>
#include <bootcount.h>
#include <cpu_func.h>
#include <env.h>
#include <fdt_support.h>
#include <lmb.h>
#include <asm/cache.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <asm/arch/hardware.h>
#include <linux/libfdt.h>
#include <linux/sizes.h>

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

/* The child of /reserved-memory named <base> or <base>@<anything> */
static int nvt_keep_find(void *blob, int parent, const char *base)
{
	size_t len = strlen(base);
	const char *name;
	int node;

	fdt_for_each_subnode(node, blob, parent) {
		name = fdt_get_name(blob, node, NULL);
		if (name && !strncmp(name, base, len) &&
		    (name[len] == '@' || !name[len]))
			return node;
	}
	return -FDT_ERR_NOTFOUND;
}

/* The node at <addr>, <size>: moved there (name and reg), or added */
static int nvt_keep_node(void *blob, int parent, const char *base,
			 phys_addr_t addr, u32 size, bool *added)
{
	int na = fdt_address_cells(blob, parent);
	int ns = fdt_size_cells(blob, parent);
	fdt32_t reg[4], *p = reg;
	char name[32];
	int node, ret;

	if (na < 1 || na > 2 || ns < 1 || ns > 2)
		return -FDT_ERR_BADNCELLS;
	snprintf(name, sizeof(name), "%s@%llx", base, (unsigned long long)addr);
	node = nvt_keep_find(blob, parent, base);
	*added = node < 0;
	if (node < 0)
		node = fdt_add_subnode(blob, parent, name);
	else if (strcmp(fdt_get_name(blob, node, NULL), name)) {
		ret = fdt_set_name(blob, node, name);
		if (ret)
			return ret;
	}
	if (node < 0)
		return node;
	if (na == 2)
		*p++ = cpu_to_fdt32(upper_32_bits(addr));
	*p++ = cpu_to_fdt32(lower_32_bits(addr));
	if (ns == 2)
		*p++ = 0;
	*p++ = cpu_to_fdt32(size);
	ret = fdt_setprop(blob, node, "reg", reg, (p - reg) * sizeof(*reg));
	return ret ?: node;
}

/*
 * The trees reserve the block in /reserved-memory at the end of the DDR
 * they describe: ramoops@<addr> (the kernel's pstore takes it) and
 * bootcount@<addr> (no-map: the kernel never touches the counter, and
 * bootcount-clear finds it by the name). Here they follow this board's
 * DDR (NT98321 measures it; the trees of the NA51103 loaders have
 * neither node, and get both). Where ${osmem} reaches the block there
 * is no counter, and both nodes go.
 */
int nvt_keep_fdt(void *blob)
{
	phys_addr_t k = nvt_keep();
	int parent, node, ret;
	bool added;

	parent = fdt_path_offset(blob, "/reserved-memory");
	if (!k) {
		while (parent >= 0 &&
		       ((node = nvt_keep_find(blob, parent, "ramoops")) >= 0 ||
			(node = nvt_keep_find(blob, parent, "bootcount")) >= 0)) {
			ret = fdt_del_node(blob, node);
			if (ret)
				return ret;
			parent = fdt_path_offset(blob, "/reserved-memory");
		}
		return 0;
	}
	if (parent < 0) {
		parent = fdt_add_subnode(blob, 0, "reserved-memory");
		if (parent < 0)
			return parent;
		ret = fdt_setprop_u32(blob, parent, "#address-cells",
				      fdt_address_cells(blob, 0)) ?:
		      fdt_setprop_u32(blob, parent, "#size-cells",
				      fdt_size_cells(blob, 0)) ?:
		      fdt_setprop_empty(blob, parent, "ranges");
		if (ret)
			return ret;
	}

	node = nvt_keep_node(blob, parent, "ramoops", k, NVT_KEEP_RAMOOPS_SIZE,
			     &added);
	if (node < 0)
		return node;
	/* 4 KiB records: dumps, the console, pmsg (the firmware's log) */
	if (added) {
		ret = fdt_setprop_string(blob, node, "compatible", "ramoops") ?:
		      fdt_setprop_u32(blob, node, "record-size", SZ_4K) ?:
		      fdt_setprop_u32(blob, node, "console-size", SZ_4K) ?:
		      fdt_setprop_u32(blob, node, "pmsg-size", SZ_4K);
		if (ret)
			return ret;
	}

	parent = fdt_path_offset(blob, "/reserved-memory");
	node = nvt_keep_node(blob, parent, "bootcount",
			     k + NVT_KEEP_RAMOOPS_SIZE, SZ_4K, &added);
	if (node < 0)
		return node;
	return added ? fdt_setprop_empty(blob, node, "no-map") : 0;
}

/*
 * The board's reservation of lo..hi, past ${osmem}, without the range the
 * tree bootm passes (${fdtaddr}) gives the two nodes: bootm reserves that
 * tree's /reserved-memory after board_lmb_reserve(), and lmb refuses a
 * reservation overlapping one it has ("ERROR: reserving fdt memory region
 * failed", once a node, on every boot). A tree without them, or with them
 * outside lo..hi, changes nothing.
 */
void nvt_keep_lmb_reserve(struct lmb *lmb, phys_addr_t lo, phys_addr_t hi,
			  void (*reserve)(struct lmb *, phys_addr_t, phys_addr_t))
{
	void *fdt = (void *)env_get_hex("fdtaddr", 0);
	struct fdt_resource r, b;
	int parent, n1, n2;

	parent = fdt && !fdt_check_header(fdt) ?
		 fdt_path_offset(fdt, "/reserved-memory") : -1;
	n1 = parent >= 0 ? nvt_keep_find(fdt, parent, "ramoops") : -1;
	n2 = parent >= 0 ? nvt_keep_find(fdt, parent, "bootcount") : -1;
	if (n1 < 0 || n2 < 0 || fdt_get_resource(fdt, n1, "reg", 0, &r) ||
	    fdt_get_resource(fdt, n2, "reg", 0, &b) || b.start != r.end + 1 ||
	    r.start < lo || b.end >= hi) {
		reserve(lmb, lo, hi);
		return;
	}
	reserve(lmb, lo, r.start);
	reserve(lmb, b.end + 1, hi);
}

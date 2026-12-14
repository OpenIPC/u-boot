// SPDX-License-Identifier: GPL-2.0+
/*
 * OpenIPC on Rockchip's NVR-class SoCs (RK3588, RK3568): the OpenIPC boot
 * layer (common/openipc.c) from misc_init_r(), after what mainline's
 * misc_init_r() in board.c does (cpuid#, serial# and the Ethernet
 * addresses from the OTP), so that a recovery over the network has its
 * MAC addresses.
 */
#include <bootcount.h>
#include <cpu_func.h>
#include <env.h>
#include <env_internal.h>
#include <fdtdec.h>
#include <init.h>
#include <openipc.h>
#include <vsprintf.h>
#include <asm/cache.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <linux/libfdt.h>
#include <linux/sizes.h>

DECLARE_GLOBAL_DATA_PTR;

/* arch/arm/mach-rockchip/board.c */
int rockchip_cpuid_from_efuse(const u32 cpuid_offset, const u32 cpuid_length,
			      u8 *cpuid);
int rockchip_cpuid_set(const u8 *cpuid, const u32 cpuid_length);
int rockchip_setup_macaddr(void);

/*
 * The kernel's mem= when the environment has none: all of the DRAM U-Boot
 * gives the kernel (the banks of sdram.c, which are what the device
 * tree's /memory gets; gd->ram_size stops below 4 GiB). The
 * Rockchip kernel reserves the media buffers itself, as CMA from its
 * device tree, instead of an MMZ pool behind mem=.
 */
static void openipc_osmem(void)
{
	u64 size = 0;
	char buf[16];
	int i;

	if (env_get("osmem"))
		return;
	for (i = 0; i < CONFIG_NR_DRAM_BANKS; i++)
		size += gd->dram[i].size;
	if (!size)
		size = gd->ram_size;
	snprintf(buf, sizeof(buf), "%lluM", size / SZ_1M);
	env_set("osmem", buf);
}

int misc_init_r(void)
{
	const u32 cpuid_length = 0x10;
	u8 cpuid[0x10];

	if (!rockchip_cpuid_from_efuse(CFG_CPUID_OFFSET, cpuid_length, cpuid) &&
	    !rockchip_cpuid_set(cpuid, cpuid_length))
		rockchip_setup_macaddr();

	openipc_osmem();
	return openipc_helper();
}

#if IS_ENABLED(CONFIG_ROCKCHIP_MASKROM_IMAGE)
/*
 * The RAM-boot build (build.sh <soc> ramboot) reads and writes no
 * environment on the board's storage: mainline's mmc_get_env_dev() would
 * take the SD card for a RAM boot (spl_decode_boot_device() maps every
 * device but MMC1 to mmc 1), and openipc_helper() saves the default
 * environment into a blank area. The default environment stays in RAM;
 * saveenv fails.
 */
enum env_location env_get_location(enum env_operation op, int prio)
{
	return prio ? ENVL_UNKNOWN : ENVL_NOWHERE;
}
#endif

/* The last page of Linux's memory in the first bank, U-Boot's */
static ulong openipc_bootcount_word(void)
{
	const char *s = env_get("osmem");
	char *end;
	u64 mem = s ? ustrtoull(s, &end, 0) : 0;
	u64 base = gd->dram[0].size ? gd->dram[0].start : gd->ram_base;
	u64 top = gd->ram_base + gd->ram_size;

	/* mem= counts from the first bank's start, past BL31's 2 MiB */
	if (mem && base + mem < top)
		top = base + mem;
	return top - SZ_4K;
}

void bootcount_store(ulong a)
{
	ulong w = openipc_bootcount_word();

	writel((CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000) | (a & 0xffff), w);
	flush_dcache_range(w & ~(ARCH_DMA_MINALIGN - 1),
			   (w & ~(ARCH_DMA_MINALIGN - 1)) + ARCH_DMA_MINALIGN);
}

ulong bootcount_load(void)
{
	u32 v = readl(openipc_bootcount_word());

	if ((v & 0xffff0000) != (CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000))
		return 0;
	return v & 0xffff;
}

/* no-map: under STRICT_DEVMEM devmem reaches no System RAM */
int ft_board_setup(void *blob, struct bd_info *bd)
{
	static const char *ramoops[] = { "ramoops" };
	struct fdt_memory r = {
		.start = openipc_bootcount_word() -
			 (OPENIPC_RK_KEEP_SIZE - SZ_4K)
	};
	char path[48];
	int off;

	r.end = r.start + OPENIPC_RK_KEEP_SIZE - SZ_4K - 1;
	off = fdt_node_offset_by_compatible(blob, -1, "ramoops");
	if (off < 0 &&
	    !fdtdec_add_reserved_memory(blob, "ramoops", &r, ramoops, 1, NULL, 0)) {
		snprintf(path, sizeof(path), "/reserved-memory/ramoops@%llx",
			 (unsigned long long)r.start);
		off = fdt_path_offset(blob, path);
	}
	r.start = openipc_bootcount_word();
	r.end = r.start + SZ_4K - 1;
	if (off < 0 ||
	    fdt_setprop_u32(blob, off, "record-size", SZ_4K) ||
	    fdt_setprop_u32(blob, off, "console-size", SZ_4K) ||
	    fdt_setprop_u32(blob, off, "pmsg-size", SZ_4K) ||
	    fdtdec_add_reserved_memory(blob, "bootcount", &r, NULL, 0, NULL,
				       FDTDEC_RESERVED_MEMORY_NO_MAP)) {
		printf("bootcount: cannot reserve it in the kernel's devicetree\n");
		return -1;
	}
	return 0;
}

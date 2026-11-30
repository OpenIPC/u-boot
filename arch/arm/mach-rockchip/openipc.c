// SPDX-License-Identifier: GPL-2.0+
/*
 * OpenIPC on Rockchip's NVR-class SoCs (RK3588, RK3568): the OpenIPC boot
 * layer (common/openipc.c) from misc_init_r(), after what mainline's
 * misc_init_r() in board.c does (cpuid#, serial# and the Ethernet
 * addresses from the OTP), so that a recovery over the network has its
 * MAC addresses.
 */
#include <env.h>
#include <init.h>
#include <openipc.h>
#include <vsprintf.h>
#include <asm/global_data.h>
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

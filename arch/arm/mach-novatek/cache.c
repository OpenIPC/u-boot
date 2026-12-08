// SPDX-License-Identifier: GPL-2.0+

#include <common.h>
#include <asm/armv7.h>
#include <asm/io.h>
#include <asm/pl310.h>
#include <asm/arch/hardware.h>

/* arch/arm/cpu/armv7/cache_v7_asm.S, built whatever SYS_DCACHE_OFF says */
void v7_invalidate_dcache_all(void);

/*
 * The Cortex-A9 dies (NA51089, NA51055 / NA51084, NA51068): the loader
 * starts U-Boot with the MMU, the data cache and the PL310 on, and lines
 * read after its last flush are still valid in the L1 data cache and in
 * the L2. cpu_init_cp15() turns the data cache off and leaves them
 * there. U-Boot then writes the kernel to DDR past both caches, and the
 * zImage decompressor turns the caches on and reads the stale lines. An
 * NT98566 with a 2 MiB zImage then stops with "XZ-compressed data is
 * corrupt", on some loader builds at every cold boot.
 *
 * cleanup_before_linux() calls this after dcache_disable(). U-Boot has
 * written nothing through either cache, the data cache has been off since
 * cpu_init_cp15(), so both are invalidated. NA51089's vendor kernel does not
 * turn the L2 on by itself, so the PL310 control register is put back as the
 * loader left it.
 */
void v7_outer_cache_disable(void)
{
	struct pl310_regs *pl310 = (struct pl310_regs *)NVT_PL310_BASE;
	u32 ways = readl(&pl310->pl310_aux_ctrl) &
		   PL310_AUX_CTRL_ASSOCIATIVITY_MASK ? 0xffff : 0xff;
	u32 ctrl = readl(&pl310->pl310_ctrl);

	/* The PL310 answers a write during a by-way operation with an error */
	while ((readl(&pl310->pl310_inv_way) |
		readl(&pl310->pl310_clean_way) |
		readl(&pl310->pl310_clean_inv_way)) & ways)
		;
	writel(0, &pl310->pl310_cache_sync);
	writel(0, &pl310->pl310_ctrl);
	writel(ways, &pl310->pl310_inv_way);
	while (readl(&pl310->pl310_inv_way) & ways)
		;
	writel(0, &pl310->pl310_cache_sync);
	writel(ctrl, &pl310->pl310_ctrl);

	v7_invalidate_dcache_all();
}

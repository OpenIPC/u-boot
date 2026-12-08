/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Xiongmai XM5xx early init.
 *
 * U-Boot runs in place from SPI NOR, and DDR is not up yet: the only RAM is
 * the 4 KiB SRAM at 0x04000000. Bring up PLLs and DDR here, on an SRAM
 * stack and without global data, so that board_init_f() can then keep its
 * stack, global data and early malloc in DRAM (CONFIG_SYS_INIT_RAM_ADDR).
 */

#include <linux/linkage.h>
#include <asm/arch/xm.h>

ENTRY(lowlevel_init)
	ldr	sp, =XM_SRAM_TOP
	push	{ip, lr}
	/*
	 * A Cortex-A9 does not invalidate its L1 D-cache at reset, and with
	 * SYS_DCACHE_OFF invalidate_dcache_all() is a stub: the kernel's
	 * decompressor would turn the D-cache on over reset garbage and hang
	 * before its first line. The XM8536D is one (MIDR 0x414fc091), and
	 * the XM8520D takes its path; the cores of the other chips are not
	 * all known. So it runs on every SoC here: where the core invalidates
	 * at reset (Cortex-A5, A7) it finds nothing to do. Nothing is cached
	 * yet and DDR is not up; the RAM build (SKIP_LOWLEVEL_INIT_ONLY),
	 * whose loader's DDR must survive, does not come here.
	 */
	bl	v7_invalidate_dcache_all
	bl	xm_early_init
	pop	{ip, pc}
ENDPROC(lowlevel_init)

/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * The boot ROM has already run the PLL and DDR script from the flash
 * header (on FY01, its first stage has) and loaded U-Boot into DDR:
 * next to nothing is left to do here.
 */

#include <linux/linkage.h>

ENTRY(lowlevel_init)
#ifdef CONFIG_FULLHAN_FY01
	/* Cortex-A7: the caches work only with ACTLR.SMP set */
	mrc	p15, 0, r0, c1, c0, 1
	orr	r0, r0, #0x40
	mcr	p15, 0, r0, c1, c0, 1
	isb
#endif
	mov	pc, lr
ENDPROC(lowlevel_init)

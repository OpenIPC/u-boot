/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "config.h"
#include "soc_priv.h"

#if CFG_FAST_BOOT
	.syntax unified
	.arch	armv7-a
	.arch_extension sec
	.arch_extension virt
	.arm
	.text

	.globl	jump_linux
	.type	jump_linux, %function
jump_linux:
	mrc	p15, 0, r12, c1, c1, 0
	orr	r3, r12, #1
	mcr	p15, 0, r3, c1, c1, 0
	isb
	mov	r3, #0
	mcrr	p15, 4, r3, r3, c14
	mcr	p15, 0, r12, c1, c1, 0
	isb
	cpsid	aif, #0x13
	mov	r12, r0
	mov	r0, #0
	bx	r12
#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "config.h"

#if CFG_MONITOR
	.syntax unified
	.arch	armv7-a
	.arch_extension sec
	.arch_extension virt
	.arm
	.section .text.keep, "ax"

	.globl	context_restore
	.type	context_restore, %function
context_restore:
	ldr	r5, [r0]
	add	r3, r0, #0x98
	ldmia	r3!, {r6-r9}
	mcr	p15, 0, r6, c12, c0, 0
	mcr	p15, 0, r7, c2, c0, 0
	mcr	p15, 0, r8, c2, c0, 1
	mcr	p15, 0, r9, c2, c0, 2
	ldmia	r3!, {r6-r9}
	mcr	p15, 0, r6, c3, c0, 0
	mcr	p15, 0, r7, c7, c4, 0
	mcr	p15, 0, r8, c10, c2, 0
	mcr	p15, 0, r9, c10, c2, 1
	ldmia	r3!, {r6-r9}
	mcr	p15, 0, r6, c13, c0, 1
	mcr	p15, 0, r7, c13, c0, 2
	mcr	p15, 0, r8, c13, c0, 3
	mcr	p15, 0, r9, c13, c0, 4
	ldr	r6, [r3], #4
	mcr	p15, 0, r6, c1, c0, 0
	bx	r5

	.globl	monitor_call
	.type	monitor_call, %function
monitor_call:
	smc	#0
	bx	lr

	.globl	cntvoff_clear
	.type	cntvoff_clear, %function
cntvoff_clear:
	cps	#0x16
	mrc	p15, 0, r1, c1, c1, 0
	orr	r0, r1, #1
	mcr	p15, 0, r0, c1, c1, 0
	isb
	mov	r0, #0
	mcrr	p15, 4, r0, r0, c14
	isb
	mcr	p15, 0, r1, c1, c1, 0
	isb
	cps	#0x13
	bx	lr

	.balign	32
	.globl	monitor_vectors
monitor_vectors:
	b	.
	b	.
	b	monitor_entry
	b	.
	b	.
	b	.
	b	.
	b	.

monitor_entry:
	push	{r0}
	mrc	p15, 0, r0, c1, c1, 0
	bic	r0, r0, #1
	mcr	p15, 0, r0, c1, c1, 0
	pop	{r0}
	push	{r4, r5}
	movw	r4, #0x808
	cmp	r0, r4
	bne	1f
	ldr	r4, =0x16001F00
	orr	r5, r1, r2
	orr	r5, r5, r3
	str	r5, [r4]
1:	pop	{r4, r5}
	push	{r0}
	mrc	p15, 0, r0, c1, c1, 0
	orr	r0, r0, #1
	mcr	p15, 0, r0, c1, c1, 0
	pop	{r0}
	isb
	dsb
	movs	pc, lr
	.ltorg
#endif

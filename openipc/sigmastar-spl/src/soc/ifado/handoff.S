/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "config.h"

#define MONITOR_STACK	0x20001600
#define IMI_CTRL	0x1F2242DC
#define IMI_STATE	0x1F2242E0
#define IMI_TRIES	0x100000

	.syntax unified
	.arch	armv7-a
	.arch_extension sec
	.arch_extension virt
	.arm
	.text

	.globl	handoff_start
handoff_start:
	cpsid	aif, #0x16
	mrc	p15, 0, r1, c1, c1, 0
	orr	r0, r1, #1
	mcr	p15, 0, r0, c1, c1, 0
	isb
	mov	r0, #0
	mcrr	p15, 4, r0, r0, c14
	isb
	mcr	p15, 0, r1, c1, c1, 0
	isb
	mrc	p15, 0, r0, c1, c1, 2
	orr	r0, r0, #0xC00
	mcr	p15, 0, r0, c1, c1, 2
	mrc	p15, 0, r0, c1, c0, 2
	orr	r0, r0, #0xF00000
	mcr	p15, 0, r0, c1, c0, 2
	isb
	ldr	sp, =MONITOR_STACK
	ldr	r0, =monitor_vectors
	mcr	p15, 0, r0, c12, c0, 1

	/* nothing may use the loader's SRAM from here on */
	ldr	r2, =IMI_CTRL
	ldrh	r1, [r2]
	orr	r1, r1, #4
	strh	r1, [r2]
	ldr	r3, =IMI_TRIES
1:	ldrh	r1, [r2, #IMI_STATE - IMI_CTRL]
	cmp	r1, #3
	subsne	r3, r3, #1
	bne	1b
	ldrh	r1, [r2]
	bic	r1, r1, #4
	orr	r1, r1, #2
	strh	r1, [r2]
	mov	r1, #1
	ldr	r2, =0x1F23FC84
	str	r1, [r2]
	ldr	r1, =0xFFFE
	ldr	r2, =0x1F203C88
	str	r1, [r2]
	mov	r1, #0x9D
	ldr	r2, =0x1F224400
	strh	r1, [r2]

	cps	#0x13
	ldr	r12, handoff_entry
	mov	r0, #0
	mov	r1, #0
	mov	r2, #0
	mov	r3, #0
	bx	r12
	.globl	handoff_entry
handoff_entry:
	.word	0
	.ltorg

	.balign	512
monitor_vectors:
	b	.
	b	.
	b	monitor_call
	b	.
	b	.
	b	.
	b	.
	b	.

/* r0 0x82000300: r1 operation, r2 field << 24 | byte, r3 value, r4 where the answer goes */
monitor_call:
#if CFG_EFUSE_SERVICE
	push	{r0-r12, lr}
	ldr	r12, =0x82000300
	cmp	r0, r12
	mvn	r0, #0
	bne	1f
	mov	r0, r4
	bl	otp_call
1:	str	r0, [sp]
	pop	{r0-r12, lr}
#else
	mvn	r0, #0
#endif
	movs	pc, lr
	.ltorg

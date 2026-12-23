/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "config.h"
#include "soc.h"
#include "soc_priv.h"

#define MONITOR_STACK	0x20001600
#define SECOND_STACK	0x20001500
#define IMI_CTRL	0x1F2242DC
#define IMI_STATE	0x1F2242E0
#define IMI_TRIES	0x100000
#define SPSR_SVC	0x1D3

	.syntax unified
	.arch	armv7-a
	.arch_extension sec
	.arch_extension virt
	.arm
	.text

	.globl	handoff_start
handoff_start:
	cpsid	aif, #0x16
	mrc	p15, 0, r0, c1, c0, 1
	orr	r0, r0, #0x73
	mcr	p15, 0, r0, c1, c0, 1
	mrrc	p15, 0, r0, r1, c15
	orr	r0, r0, #0x06000000
	orr	r0, r0, #0xA400
	mcrr	p15, 0, r0, r1, c15
	mrrc	p15, 1, r0, r1, c15
	orr	r0, r0, #0x40
	mcrr	p15, 1, r0, r1, c15
	isb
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
	mov	r0, #0x40000000
	mcr	p10, 7, r0, cr8, cr0, 0
	ldr	r0, =monitor_vectors
	mcr	p15, 0, r0, c12, c0, 1
	ldr	r0, =6000000
	mcr	p15, 0, r0, c14, c0, 0
	ldr	sp, =MONITOR_STACK

	mrc	p15, 0, r4, c0, c0, 5
	tst	r4, #0x40000000
	movne	r4, #0
	tst	r4, #0x01000000
	lsrne	r4, r4, #8
	ands	r4, r4, #0xFF
	bne	second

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
	ldr	r2, =0x1F2046C0
	ldrh	r0, [r2]
	tst	r0, #0x200
	ldreq	r2, =0x1F203E7C
	strheq	r1, [r2]
	ldr	r0, =handoff_start
#if CFG_FAST_BOOT
	adr	r3, handoff_args
	ldm	r3, {r6-r9}
	cmp	r9, #0
	bne	1f
#endif
	bl	smp_release
1:	ldr	r5, handoff_entry
#if CFG_OPTEE
	ldr	r6, handoff_optee
	cmp	r6, #0
	bne	enter_optee
#endif
	b	enter

second:
	ldr	sp, =SECOND_STACK
	bl	gic_sysregs
	mov	r0, r4
	bl	smp_wait
	mov	r5, r0
#if CFG_OPTEE
	cmp	r1, #0
	moveq	r6, r0
	beq	enter_optee
#endif
#if CFG_FAST_BOOT
	mov	r6, r1
	mov	r7, #0
	mov	r8, #0
#endif

enter:
	mrc	p15, 0, r1, c1, c1, 0
	orr	r1, r1, #1
	bic	r1, r1, #0x80
#if CFG_FAST_BOOT
	cmp	r6, #0
	biceq	r1, r1, #1
#endif
	mcr	p15, 0, r1, c1, c1, 0
	isb
	ldr	r0, =SPSR_SVC
	msr	spsr_cxsf, r0
	mov	lr, r5
	mov	r0, #0
#if CFG_FAST_BOOT
	mov	r1, r7
	mov	r2, r8
#else
	mov	r1, #0
	mov	r2, #0
#endif
	mov	r3, #0
	movs	pc, lr
#if CFG_FAST_BOOT
	/* the normal world or not, r1, r2, the second core has its orders */
	.globl	handoff_args
handoff_args:
	.word	1, 0, 0, 0
#endif
#if CFG_OPTEE
enter_optee:
	cps	#0x13
	mov	lr, r5
	cps	#0x16
	ldr	r0, =SPSR_SVC
	msr	spsr_cxsf, r0
	mov	lr, r6
	mov	r0, #0
	mov	r1, #0
	mov	r2, #0
	mov	r3, #0
	movs	pc, lr
	.globl	handoff_optee
handoff_optee:
	.word	0
#endif
	.globl	handoff_entry
handoff_entry:
	.word	0

	.ltorg

	.org	0x200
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

gic_sysregs:
	mrc	p15, 6, r0, c12, c12, 5
	orr	r0, r0, #0xF
	mcr	p15, 6, r0, c12, c12, 5
	mrc	p15, 0, r3, c1, c1, 0
	orr	r1, r3, #1
	mcr	p15, 0, r1, c1, c1, 0
	isb
	mrc	p15, 4, r0, c12, c9, 5
	orr	r0, r0, #0xF
	mcr	p15, 4, r0, c12, c9, 5
	mov	r2, #1
	mcr	p15, 0, r2, c12, c12, 5
	isb
	bic	r3, r3, #1
	mcr	p15, 0, r3, c1, c1, 0
	isb
	mcr	p15, 0, r2, c12, c12, 5
	isb
	mov	r0, #0xF0
	mcr	p15, 0, r0, c4, c6, 0
	mcr	p15, 0, r2, c12, c12, 6
	mov	r0, #3
	mcr	p15, 0, r0, c12, c12, 7
	isb
	bx	lr
	.ltorg

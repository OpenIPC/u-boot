/* SPDX-License-Identifier: GPL-2.0-or-later */
	.syntax unified
	.arch	armv7-a
	.arch_extension sec
	.arch_extension virt
	.arm
	.text

	.globl	gic_cpu_init
	.type	gic_cpu_init, %function
gic_cpu_init:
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

	.globl	mmu_on
	.type	mmu_on, %function
mmu_on:
	mov	r1, #0
	mcr	p15, 0, r1, c8, c7, 0
	mcr	p15, 0, r1, c7, c5, 0
	mcr	p15, 0, r1, c7, c5, 6
	mcr	p15, 0, r1, c2, c0, 2
	mcr	p15, 0, r0, c2, c0, 0
	mov	r1, #1
	mcr	p15, 0, r1, c3, c0, 0
	dsb
	isb
	mrc	p15, 0, r1, c1, c0, 0
	bic	r1, r1, #0x30000000
	bic	r1, r1, #0x2
	orr	r1, r1, #0x1800
	orr	r1, r1, #0x5
	mcr	p15, 0, r1, c1, c0, 0
	isb
	bx	lr

	.globl	mmu_off
	.type	mmu_off, %function
mmu_off:
	push	{r4-r11, lr}
	dmb
	mrc	p15, 1, r0, c0, c0, 1
	ands	r3, r0, #0x7000000
	mov	r3, r3, lsr #23
	beq	4f
	mov	r10, #0
1:	add	r2, r10, r10, lsr #1
	mov	r1, r0, lsr r2
	and	r1, r1, #7
	cmp	r1, #2
	blt	3f
	mcr	p15, 2, r10, c0, c0, 0
	isb
	mrc	p15, 1, r1, c0, c0, 0
	and	r2, r1, #7
	add	r2, r2, #4
	ldr	r4, =0x3FF
	ands	r4, r4, r1, lsr #3
	clz	r5, r4
	ldr	r7, =0x7FFF
	ands	r7, r7, r1, lsr #13
2:	mov	r9, r4
5:	orr	r11, r10, r9, lsl r5
	orr	r11, r11, r7, lsl r2
	mcr	p15, 0, r11, c7, c14, 2
	subs	r9, r9, #1
	bge	5b
	subs	r7, r7, #1
	bge	2b
3:	add	r10, r10, #2
	cmp	r3, r10
	bgt	1b
4:	mov	r10, #0
	mcr	p15, 2, r10, c0, c0, 0
	dsb
	isb
	mrc	p15, 0, r0, c1, c0, 0
	bic	r0, r0, #0x5
	mcr	p15, 0, r0, c1, c0, 0
	isb
	mov	r0, #0
	mcr	p15, 0, r0, c8, c7, 0
	mcr	p15, 0, r0, c7, c5, 0
	mcr	p15, 0, r0, c7, c5, 6
	dsb
	isb
	pop	{r4-r11, pc}

	.globl	jump_arm
	.type	jump_arm, %function
jump_arm:
	mov	r12, r0
	mov	r0, #0
	mov	r1, #0
	mov	r2, #0
	mov	r3, #0
	bx	r12
	.ltorg

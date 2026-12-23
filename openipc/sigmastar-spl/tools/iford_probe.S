/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What a system finds: its core, registers, world, tags and the images loaded beside it. */
	.syntax unified
	.arch	armv7-a
	.arch_extension sec
	.arm
	.equ	THR, 0x1F221000
	.equ	CPU_FLAGS, 0x1F204054
	.globl _start
_start:
	mov	r4, r0
	mov	r5, r1
	mov	r6, r2
	mrs	r7, cpsr
	cpsid	aif
	adr	r0, _start
	add	sp, r0, #0x7000
	add	r0, r0, #vectors - _start
	mcr	p15, 0, r0, c12, c0, 0
	isb
#if TAG == 0x22
	/* the flash is free */
	ldr	r1, =CPU_FLAGS
	ldrh	r0, [r1]
	orr	r0, r0, #1
	strh	r0, [r1]
	dsb
	sev
	ldr	r2, =WAIT
1:	subs	r2, r2, #1
	bne	1b
#endif
	ldr	r0, =name
	bl	text
	ldr	r0, =TAG
	bl	hex
	mrc	p15, 0, r0, c0, c0, 5
	and	r0, r0, #3
	bl	hex
	mov	r0, r4
	bl	hex
	mov	r0, r5
	bl	hex
	mov	r0, r6
	bl	hex
	bic	r0, r7, #0xF0000000
	bl	hex
	mrc	p15, 0, r0, c1, c0, 0
	bl	hex
	mrc	p15, 0, r0, c14, c0, 0
	bl	hex
	/* a trap here means the normal world */
	mov	r0, #0
	mrc	p15, 0, r0, c1, c1, 0
	bl	hex
	ldr	r1, =TAGS
	bl	tags
	ldr	r1, =0x22000000
	ldr	r2, =0x10000
	bl	sum
	ldr	r1, =0x22800000
	ldr	r2, =0x10000
	bl	sum
	ldr	r0, =end
	bl	text
2:	wfe
	b	2b

	.balign	32
vectors:
	b	.
	b	undefined
	b	.
	b	.
	b	.
	b	.
	b	.
	b	.
undefined:
	ldr	r0, =0xBAD
	movs	pc, lr

/* the words of both tags, the characters of the command line */
tags:	push	{r4, lr}
	mov	r4, r1
	mov	r2, #7 * 4
	bl	sum
	add	r1, r4, #7 * 4
	mov	r0, #0
3:	ldrb	r3, [r1], #1
	cmp	r3, #0
	eorne	r0, r3, r0, ror #27
	bne	3b
	pop	{r4, lr}
	b	hex
sum:	mov	r0, #0
	cmp	r2, #0
	beq	hex
5:	ldr	r3, [r1], #4
	eor	r0, r3, r0, ror #27
	subs	r2, r2, #4
	bne	5b
hex:	push	{r4, r5, lr}
	mov	r4, r0
	mov	r5, #8
6:	ror	r4, r4, #28
	and	r0, r4, #15
	cmp	r0, #10
	addlo	r0, r0, #48
	addhs	r0, r0, #87
	bl	out
	subs	r5, r5, #1
	bne	6b
	mov	r0, #32
	bl	out
	pop	{r4, r5, pc}
text:	push	{r4, lr}
	mov	r4, r0
7:	ldrb	r0, [r4], #1
	cmp	r0, #0
	popeq	{r4, pc}
	bl	out
	b	7b
out:	ldr	r3, =THR
	strb	r0, [r3]
	bx	lr
	.ltorg
name:	.asciz	"\r\n<probe "
end:	.asciz	">\r\n"
	.balign	16

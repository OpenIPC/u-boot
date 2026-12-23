/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What a kernel finds: prints its registers, world, tags, PSCI and starts the second core. */
	.syntax unified
	.arch	armv7-a
	.arch_extension sec
	.arm
	.equ	FIFO, 0x1F220E5C
	.equ	URDMA, 0x1F220E00
	.equ	THR, 0x1F221000
	.equ	TABLE, 0x20
	.globl _start
_start:
	b	1f
	.space	0x1C
	.word	0x5F4B5452, SIZE, 0, LOAD
1:	cpsid	aif
	mov	r4, r0
	mov	r5, r1
	mov	r6, r2
	mrc	p15, 0, r0, c0, c0, 5
	ands	r0, r0, #3
	bne	second
	ldr	sp, =LOAD + 0xF000
	ldr	r0, =name
	bl	text
	ldr	r0, =TAG
	bl	hex
	mov	r0, r5
	bl	hex
	mov	r0, r6
	bl	hex
	mrs	r0, cpsr
	bic	r0, r0, #0xF0000000
	bl	hex
	mrc	p15, 0, r0, c1, c0, 0
	bl	hex
	mrc	p15, 0, r0, c14, c0, 0
	bl	hex
	mov	r1, r6
	bl	tags
	ldr	r1, =0x21000000
	cmp	r6, #0
	moveq	r2, #0
	ldrne	r2, =0x10000
	bl	sum
	ldr	r0, =0x84000000
	smc	#0
	bl	hex
	ldr	r0, =0x84000004
	mov	r1, #1
	mov	r2, #0
	smc	#0
	bl	hex
	ldr	r0, =0x84000003
	mov	r1, #1
	ldr	r2, =LOAD
	mov	r3, #0
	smc	#0
	bl	hex
2:	wfe
	b	2b

second:	ldr	sp, =LOAD + 0xE000
	ldr	r2, =0x400000
3:	subs	r2, r2, #1
	bne	3b
	ldr	r0, =other
	bl	text
	ldr	r0, =TAG
	bl	hex
	mrs	r0, cpsr
	bic	r0, r0, #0xF0000000
	bl	hex
	ldr	r0, =end
	bl	text
4:	wfe
	b	4b

tags:	mov	r2, #0
	cmp	r1, #0
	beq	sum
	mov	r3, r1
9:	ldr	r0, [r3]
	add	r3, r3, r0, lsl #2
	cmp	r0, #0
	cmpne	r0, #0x100
	blo	9b
	add	r3, r3, #8
	sub	r2, r3, r1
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
	beq	8f
	bl	out
	b	7b
8:	pop	{r4, pc}
out:	ldr	r3, =URDMA
	ldrb	r3, [r3]
	tst	r3, #2
	ldrne	r3, =FIFO
	ldreq	r3, =THR
	strb	r0, [r3]
	bx	lr
	.ltorg
name:	.asciz	"\r\n<probe "
other:	.asciz	"\r\n<second "
end:	.asciz	">\r\n"
	.balign	16

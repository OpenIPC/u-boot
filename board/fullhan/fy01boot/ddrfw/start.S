/* SPDX-License-Identifier: GPL-2.0+ */
	.syntax	unified
	.cpu	cortex-m0
	.thumb

	.section .vectors, "a"
	.word	__stack_top
	.word	reset + 1
	.rept	46
	.word	hang + 1
	.endr

	.text
	.globl	reset
	.thumb_func
reset:
	ldr	r0, =__bss_start
	ldr	r1, =__bss_end
	movs	r2, #0
1:	cmp	r0, r1
	bhs	2f
	stmia	r0!, {r2}
	b	1b
2:	bl	ddrfw
	.thumb_func
hang:
	b	hang

	.globl	memset
	.thumb_func
memset:
	adds	r2, r0, r2
	mov	r3, r0
1:	cmp	r3, r2
	bhs	2f
	strb	r1, [r3]
	adds	r3, #1
	b	1b
2:	bx	lr

	/* volatile u32 *paced(u32 addr) */
	.globl	paced
	.thumb_func
paced:
	movs	r1, #14
1:	subs	r1, #1
	bne	1b
	bx	lr

	/* void delay(u32 n): n * 90 cycles */
	.globl	delay
	.thumb_func
delay:
	movs	r1, #22
	muls	r0, r1
1:	nop
	subs	r0, #1
	bne	1b
	bx	lr

	/* u32 udiv(u32 n, u32 d), rounded down; 0 for d = 0 */
	.globl	udiv
	.thumb_func
udiv:
	push	{r4, lr}
	movs	r2, #0
	movs	r3, #0
	cmp	r1, #0
	beq	3f
	movs	r4, #32
1:	lsls	r2, r2, #1
	lsls	r0, r0, #1
	adcs	r3, r3
	cmp	r3, r1
	blo	2f
	subs	r3, r3, r1
	adds	r2, #1
2:	subs	r4, #1
	bne	1b
3:	movs	r0, r2
	pop	{r4, pc}

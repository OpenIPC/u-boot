/* SPDX-License-Identifier: GPL-2.0-or-later */
	.syntax unified
	.macro	barrier
#if __ARM_ARCH >= 7
	dsb
	isb
#else
	mcr	p15, 0, r0, c7, c10, 4
	mcr	p15, 0, r0, c7, c5, 4
#endif
	.endm
	.arm
	.section .head, "ax"
	.globl _start
_start:
	cpsid	aif, #0x13
	ldr	r0, =SPL_SCTLR
	mcr	p15, 0, r0, c1, c0, 0
	mov	r0, #0
	mcr	p15, 0, r0, c8, c7, 0
	mcr	p15, 0, r0, c7, c5, 0
	mcr	p15, 0, r0, c7, c5, 6
	barrier
	ldr	sp, =__stack_top
	ldr	r0, =__bss_start
	ldr	r1, =__bss_end
	mov	r2, #0
1:	cmp	r0, r1
	strlo	r2, [r0], #4
	blo	1b
	bl	spl_main
	.ltorg

	.globl	enter
enter:
	mov	r3, r0
	mov	r0, #0
	mcr	p15, 0, r0, c7, c5, 0
	mcr	p15, 0, r0, c7, c5, 6
	barrier
	ldr	r1, =9999
	ldr	r2, =0xA0000100
	bx	r3

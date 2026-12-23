/* SPDX-License-Identifier: GPL-2.0-or-later */
	.syntax unified
	.arch	armv7-a
	.arch_extension sec
	.arm
	.section .text.bl31_enter, "ax"

	.globl	bl31_enter
	.type	bl31_enter, %function
bl31_enter:
	ldr	r4, =bl31_args
	ldm	r4, {r1-r3}
	ldr	r0, =0xA00A
	dsb
	isb
	smc	#0
	b	.
	.ltorg

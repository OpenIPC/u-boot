/* SPDX-License-Identifier: GPL-2.0+ */
	.section .text.start, "ax"
	.globl	_start
_start:
	b	reset
	.ascii	"ANYKAH3B"
	.space	0x1f4			@ L2 buffer 0: the DMA goes through it
reset:
	msr	CPSR_c, #0xd3
	ldr	sp, =0x480014f8
	bl	stage_main
	bx	r0
	.ltorg

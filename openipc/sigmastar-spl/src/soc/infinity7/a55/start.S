/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "config.h"
#include "soc.h"

#define POST_REG	0x1F200800

	.syntax unified
	.arm
	.section .head, "ax"
	.globl _start
_start:
	b	reset
	.ascii	"IPL_"
	.word	0
	.word	0
	.space	16
#if CFG_EFUSE_SERVICE
	push	{r0-r12, lr}
	blx	otp_service
	pop	{r0-r12, lr}
	mov	pc, lr
#else
	mov	pc, lr
	.space	12
#endif
reset:
	cpsid	aif, #SOC_CPU_MODE
#if CFG_POST_CODES
	ldr	r7, =POST_REG
	ldr	r6, =0xA001
	str	r6, [r7]
#endif
	ldr	sp, =__stack_top
#if CFG_POST_CODES
	ldr	r6, =0xA002
	str	r6, [r7]
#endif
	mov	r0, #0xF00000
	mcr	p15, 0, r0, c1, c0, 2
	isb
	mov	r0, #0x40000000
	mcr	p10, 7, r0, cr8, cr0, 0
	.globl entry
entry:
	ldr	r0, =__bss_start
	ldr	r1, =__bss_end
	mov	r2, #0
1:	cmp	r0, r1
	strlo	r2, [r0], #4
	blo	1b
	bl	boot
	.ltorg

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "config.h"
#include "soc.h"

#define POST_REG	0x1F200800
#ifndef SOC_SERVICE_ALIGN
#define SOC_SERVICE_ALIGN	32
#endif

	.syntax unified
	.arm
	.section .head, "ax"
	.globl _start
_start:
	b	reset
	.ascii	"IPL_"
	.word	0
	.word	0
#ifdef SOC_IPL_HEADER
	.space	16
#endif
#if CFG_EFUSE_SERVICE && !defined(SOC_SMC_SERVICE)
	.balign	SOC_SERVICE_ALIGN
	push	{r0-r12, lr}
	blx	otp_service
	pop	{r0-r12, lr}
	mov	pc, lr
#elif defined(SOC_IPL_HEADER) && SOC_IPL_HEADER == 0x30
	mov	pc, lr
	.space	12
#endif
reset:
#ifdef SOC_CPU_MODE
	cpsid	aif, #SOC_CPU_MODE
#else
	cpsid	aif
#endif
#if CFG_POST_CODES
	ldr	r7, =POST_REG
	ldr	r6, =0xA001
	str	r6, [r7]
#endif
	ldr	sp, =__stack_top
	/* without the SMP bit the caches stay off */
#ifdef SOC_SMP_ACTLR
	mrc	p15, 0, r0, c1, c0, 1
	orr	r0, r0, #0x40
	mcr	p15, 0, r0, c1, c0, 1
#endif
#ifdef SOC_SMP_CPUECTLR
	mrrc	p15, 1, r0, r1, c15
	orr	r0, r0, #0x40
	mcrr	p15, 1, r0, r1, c15
#endif
	mrc	p15, 0, r0, c1, c1, 2
	orr	r0, r0, #0xC00
	mcr	p15, 0, r0, c1, c1, 2
	mov	r0, #0xF00000
	mcr	p15, 0, r0, c1, c0, 2
	isb
	mov	r0, #0x40000000
	mcr	p10, 7, r0, cr8, cr0, 0
#if CFG_POST_CODES && !defined(SOC_POST_AT_ENTRY)
	ldr	r6, =0xA002
	str	r6, [r7]
#endif
	.globl entry
entry:
#if CFG_POST_CODES && defined(SOC_POST_AT_ENTRY)
	ldr	r7, =POST_REG
	ldr	r6, =0xA002
	str	r6, [r7]
#endif
	ldr	r0, =__bss_start
	ldr	r1, =__bss_end
	mov	r2, #0
1:	cmp	r0, r1
	strlo	r2, [r0], #4
	blo	1b
	bl	boot
	.ltorg

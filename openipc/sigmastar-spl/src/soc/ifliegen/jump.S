/* SPDX-License-Identifier: GPL-2.0-or-later */
	.syntax unified
	.arch	armv7-a
	.arch_extension sec
	.arm
	.section .text.system_stub, "ax"

	.globl	system_stub, system_stub_end
	.balign	4
system_stub:
	adr	r8, system_stub_end
	ldm	r8, {r0-r6}
	cmp	r0, #0
	smcne	#0
	mov	r0, #0
	mov	r1, r4
	mov	r2, r5
	bx	r6
system_stub_end:

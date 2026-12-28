/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * FY01's first stage. The mask ROM copies it from the start of the flash to
 * SRAM, behind the 0x100-byte header fy01-image.py writes, and enters here.
 */

	.section .text.start, "ax"
	.arm
	.globl	_start
_start:
	cpsid	aif, #0x13			/* SVC, nothing interrupts */

	/* MMU and data cache off, whatever the ROM left; I-cache on */
	mrc	p15, 0, r0, c1, c0, 0
	bic	r0, r0, #0x5			/* M, C */
	bic	r0, r0, #0x2000			/* V: vectors at VBAR */
	orr	r0, r0, #0x1800			/* I, Z */
	mov	r1, #0
	mcr	p15, 0, r1, c7, c5, 0		/* ICIALLU */
	mcr	p15, 0, r1, c8, c7, 0		/* TLBIALL */
	dsb
	mcr	p15, 0, r0, c1, c0, 0
	isb

	ldr	sp, =__stack_top
	ldr	r0, =__bss_start
	ldr	r1, =__bss_end
	mov	r2, #0
1:	cmp	r0, r1
	strlo	r2, [r0], #4
	blo	1b

	bl	fy01boot
2:	wfe
	b	2b

	.ltorg

	/* fy01-image.py looks for the mark, and puts U-Boot's length after it */
	.section .rodata.size, "a"
	.balign	4
	.ascii	"UBOOTLEN"
	.globl	uboot_size
uboot_size:
	.word	0

	.section .rodata.fw, "a"
	.balign	4
	.globl	ddr_fw, ddr_fw_end
ddr_fw:
	.incbin	"ddr.fw"
ddr_fw_end:

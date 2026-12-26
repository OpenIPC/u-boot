/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Linux's PSCI: a secure monitor for both cores in the last 128 KiB of the DRAM. monitor.c
 * answers the calls. Position independent, linked at 0. All its memory is uncached: the
 * secure world's MMU stays off. */
	.syntax unified
	.arch	armv7-a
	.arch_extension sec
	.arch_extension virt
	.arm
	.section .text.psci, "ax"

#define GICD			0x16001000
#define GICD_TYPER		0x004
#define GICD_IGROUPR		0x080
#define GICD_ICENABLER		0x180
#define GICD_IPRIORITYR		0x400
#define GICC			0x16002000
#define GICC_PMR		0x004
#define GICC_NO_BYPASS		0x1E0
#define GICC_SECURE		(GICC_NO_BYPASS | 9)	/* group 0, as FIQs */
#define PRIORITIES		0x80808080
#define CORE_START		0x1F20404C	/* 1020.13 high, .14 low, .15 wake, .16 magic */
#define CORE_MAGIC		0xBEEF
#define CORE_WAKE		3		/* two bits for each core */
#define SRAM			0xA0000000
#define SRAM_SIZE		0x20000
#define SRAM_STACK		0x1880
#define SRAM_OPEN		0x1F23FC84
#define SECURE_OPEN		0x1F23FC80
#define FUSES			0x1F203EC0
#define SECURE_FUSED		0x0200

#define TIMER_HZ		6000000
#define SCTLR_OFF		0x00C50078
#define SCTLR_NORMAL		0x00C50038
#define SPSR_SVC		0x1D3
#define SPSR_THUMB		0x20

#define CORES			2
#define CORE_ON			0
#define CORE_OFF		1
#define CORE_PENDING		2
#define ROOM			0x20000		/* the stacks are at its end */
#define STACK_SHIFT		10

	.globl	psci_start, psci_resume, core_wait, core_restart, cache_off, sram_run, cores, resume_at
	.hidden	psci_start, psci_resume, core_wait, core_restart, cache_off, sram_run, cores, resume_at
	.hidden	smc_call
	.type	core_wait, %function
	.type	core_restart, %function
	.type	cache_off, %function
	.type	sram_run, %function
psci_start:
	b	psci_cold
	b	.
	b	smc_entry
	b	.
	b	.
	b	.
	b	.
	b	.

/* the first core, from the loader after a suspend */
psci_resume:
	adrl	r0, resume_at
	ldm	r0, {r5, r6}
	b	1f

/* the first core, from the loader: r0 is what to enter as the normal world */
psci_cold:
	mov	r5, r0
	mov	r6, #0
1:	bl	core_init
	mov	r11, #0
	ldr	r1, =GICD
	str	r11, [r1]
	ldr	r2, [r1, #GICD_TYPER]
	and	r2, r2, #0x1F
	add	r3, r1, #GICD_IGROUPR
	add	r8, r1, #GICD_IPRIORITYR
	mvn	r0, #0
	ldr	r7, =PRIORITIES
1:	cmp	r2, #0
	beq	3f
	str	r0, [r3, r2, lsl #2]
	add	r9, r8, r2, lsl #5
	mov	r10, #8
2:	str	r7, [r9], #4
	subs	r10, r10, #1
	bne	2b
	sub	r2, r2, #1
	b	1b
3:	mov	r0, #1
	str	r0, [r1]

	ldr	r1, =SRAM
	mov	r2, #SRAM_SIZE
1:	str	r11, [r1], #4
	subs	r2, r2, #4
	bne	1b
	dsb
	ldr	r1, =SRAM_OPEN
	ldrb	r0, [r1]
	orr	r0, r0, #1
	strb	r0, [r1]
	ldr	r1, =FUSES
	ldrh	r0, [r1]
	tst	r0, #SECURE_FUSED
	ldrne	r1, =SECURE_OPEN
	ldrbne	r0, [r1]
	orrne	r0, r0, #1
	strbne	r0, [r1]

	/* the boot ROM holds the other core until it sees the magic number */
	adr	r0, core_wait
	ldr	r1, =CORE_START
	ldr	r2, =CORE_MAGIC
	lsr	r3, r0, #16
	uxth	r0, r0
1:	strh	r0, [r1, #4]
	ldrh	r7, [r1, #4]
	cmp	r7, r0
	bne	1b
1:	strh	r3, [r1]
	ldrh	r7, [r1]
	cmp	r7, r3
	bne	1b
1:	strh	r2, [r1, #12]
	ldrh	r7, [r1, #12]
	cmp	r7, r2
	bne	1b
	dsb
	sev
	b	normal_world

/* the other core, from the boot ROM or after CPU_OFF */
core_wait:
	bl	core_init
	adrl	r7, cores
	add	r7, r7, r4, lsl #4
1:	ldr	r0, [r7]
	cmp	r0, #CORE_PENDING
	wfene
	bne	1b
	ldr	r5, [r7, #4]
	ldr	r6, [r7, #8]
	ldr	r1, =CORE_START
	mov	r2, #CORE_WAKE
	lsl	r3, r4, #1
	lsl	r2, r2, r3
	ldrh	r0, [r1, #8]
	bic	r0, r0, r2
	strh	r0, [r1, #8]
	mov	r0, #CORE_ON
	str	r0, [r7]
	dsb
	b	normal_world

/* as after a reset, to r0 with r1 in its r0 */
core_restart:
	mov	r5, r0
	mov	r6, r1
	bl	core_init

/* r5 the address, r6 its r0 */
normal_world:
	mov	r0, #1
	mcr	p15, 0, r0, c1, c1, 0
	isb
	ldr	r0, =SCTLR_NORMAL
	mcr	p15, 0, r0, c1, c0, 0
	mov	r0, #0
	mcr	p15, 0, r0, c12, c0, 0
	mcr	p15, 0, r0, c2, c0, 2
	mcr	p15, 0, r0, c8, c7, 0
	mcrr	p15, 4, r0, r0, c14
	mrc	p15, 4, r0, c14, c1, 0
	orr	r0, r0, #3
	mcr	p15, 4, r0, c14, c1, 0
	dsb
	isb
	ldr	r0, =SPSR_SVC
	tst	r5, #1
	orrne	r0, r0, #SPSR_THUMB
	bic	lr, r5, #1
	msr	spsr_cxsf, r0
	mov	r0, r6
	mov	r1, #0
	mov	r2, #0
	mov	r3, #0
	movs	pc, lr

/* returns the core's number in r4; keeps r5, r6 */
core_init:
	mov	r7, lr
	cpsid	aif, #0x16
	mov	r0, #0
	mcr	p15, 0, r0, c1, c1, 0
	isb
	ldr	r1, =SCTLR_OFF
	mcr	p15, 0, r1, c1, c0, 0
	mcr	p15, 0, r0, c7, c5, 0
	mcr	p15, 0, r0, c8, c7, 0
	dsb
	isb
	mrc	p15, 0, r0, c1, c0, 1
	orr	r0, r0, #0x40
	mcr	p15, 0, r0, c1, c0, 1
	mrc	p15, 0, r0, c1, c1, 2
	and	r0, r0, #0x70000
	orr	r0, r0, #0xC00
	mcr	p15, 0, r0, c1, c1, 2
	mov	r0, #0xF00000
	mcr	p15, 0, r0, c1, c0, 2
	adrl	r0, psci_start
	mcr	p15, 0, r0, c12, c0, 1
	ldr	r0, =TIMER_HZ
	mcr	p15, 0, r0, c14, c0, 0
	isb
	mrc	p15, 0, r4, c0, c0, 5
	and	r4, r4, #CORES - 1
	adrl	r0, psci_start
	add	r0, r0, #ROOM
	sub	sp, r0, r4, lsl #STACK_SHIFT
	ldr	r1, =GICD
	mvn	r0, #0
	str	r0, [r1, #GICD_ICENABLER]
	str	r0, [r1, #GICD_IGROUPR]
	add	r1, r1, #GICD_IPRIORITYR
	ldr	r0, =PRIORITIES
	mov	r2, #8
1:	str	r0, [r1], #4
	subs	r2, r2, #1
	bne	1b
	ldr	r1, =GICC
	mov	r0, #0xFF
	str	r0, [r1, #GICC_PMR]
	ldr	r0, =GICC_SECURE
	str	r0, [r1]
	bx	r7

smc_entry:
	push	{r0-r12, lr}
	mov	r0, sp
	bl	smc_call
	pop	{r0-r12, lr}
	movs	pc, lr

/* writes back and turns off the normal world's cache, levels 1 to r0, and leaves coherency */
cache_off:
	push	{r4-r11, lr}
	mov	r11, r0
	mrc	p15, 0, r0, c1, c0, 0
	bic	r0, r0, #4
	mcr	p15, 0, r0, c1, c0, 0
	isb
	mov	r10, #0
3:	lsl	r8, r10, #1
	mcr	p15, 2, r8, c0, c0, 0
	isb
	mrc	p15, 1, r1, c0, c0, 0
	and	r2, r1, #7
	add	r2, r2, #4
	ubfx	r3, r1, #3, #10
	ubfx	r4, r1, #13, #15
	clz	r5, r3
1:	mov	r6, r3
2:	lsl	r0, r6, r5
	orr	r0, r0, r4, lsl r2
	orr	r0, r0, r8
	mcr	p15, 0, r0, c7, c14, 2
	subs	r6, r6, #1
	bpl	2b
	subs	r4, r4, #1
	bpl	1b
	dsb
	add	r10, r10, #1
	cmp	r10, r11
	blo	3b
	mov	r0, #0
	mcr	p15, 2, r0, c0, c0, 0
	clrex
	mrc	p15, 0, r0, c1, c0, 1
	bic	r0, r0, #0x40
	mcr	p15, 0, r0, c1, c0, 1
	isb
	dsb
	pop	{r4-r11, pc}

/* to code in the SRAM, with its stack there */
sram_run:
	ldr	sp, =SRAM + SRAM_STACK
	mov	r1, #0
	mcr	p15, 0, r1, c7, c5, 0
	dsb
	isb
	bx	r0

	.ltorg

/* state, address, r0 */
	.balign	16
cores:
	.word	CORE_ON, 0, 0, 0
	.word	CORE_OFF, 0, 0, 0
resume_at:
	.word	0, 0

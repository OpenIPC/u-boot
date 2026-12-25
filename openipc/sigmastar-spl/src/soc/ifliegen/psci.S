/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Linux's PSCI: a secure monitor for both cores in the last 128 KiB of the DRAM.
 * Position independent. All its memory is uncached: the secure world's MMU stays off. */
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
#define PM_POR			0x1F000C04
#define WDT_CLEAR		0x1F006008
#define CHIP_REVISION		0x1F003D9C
#define FLASH_RESET		0x1F007E74
#define CHIP_RESET		0x1F001CB8
#define CHIP_RESET_KEY		0x79
#define SRAM			0xA0000000
#define SRAM_SIZE		0x20000
#define SRAM_OPEN		0x1F23FC84
#define SECURE_OPEN		0x1F23FC80
#define FUSES			0x1F203EC0
#define SECURE_FUSED		0x0200

#define TIMER_HZ		6000000
#define SCTLR_OFF		0x00C50078
#define SCTLR_NORMAL		0x00C50038
#define SPSR_SVC		0x1D3
#define SPSR_THUMB		0x20

#define FN_VERSION		0x84000000
#define VERSION_1_1		0x00010001
#define NOT_SUPPORTED		-1
#define INVALID_PARAMETERS	-2
#define ALREADY_ON		-4
#define ON_PENDING		-5
#define NO_MIGRATION		2

#define CORES			2
#define CORE_ON			0
#define CORE_OFF		1
#define CORE_PENDING		2
#define STACK_SIZE		0x80

	.globl	psci_image, psci_cold, psci_image_end
	.balign	32
psci_image:
	b	.
	b	.
	b	smc_entry
	b	.
	b	.
	b	.
	b	.
	b	.

/* the first core, from the loader: r0 is what to enter as the normal world */
psci_cold:
	mov	r5, r0
	mov	r6, #0
	bl	core_init
	ldr	r1, =GICD
	str	r6, [r1]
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
1:	str	r6, [r1], #4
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
	adr	r0, psci_warm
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
psci_warm:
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
	adr	r0, psci_image
	mcr	p15, 0, r0, c12, c0, 1
	ldr	r0, =TIMER_HZ
	mcr	p15, 0, r0, c14, c0, 0
	isb
	mrc	p15, 0, r4, c0, c0, 5
	and	r4, r4, #CORES - 1
	adrl	r1, stacks
	add	r0, r4, #1
	add	sp, r1, r0, lsl #7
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
	push	{r1-r12, lr}
	ldr	r12, =FN_VERSION
	sub	r12, r0, r12
	mvn	r0, #0
	cmp	r12, #(calls_end - calls) / 4
	bhs	1f
	adr	lr, calls
	ldr	r12, [lr, r12, lsl #2]
	cmp	r12, #0
	beq	1f
	add	r12, r12, lr
	blx	r12
1:	pop	{r1-r12, lr}
	movs	pc, lr

calls:
	.word	fn_version - calls
	.word	0
	.word	fn_cpu_off - calls
	.word	fn_cpu_on - calls
	.word	fn_affinity_info - calls
	.word	0
	.word	fn_migrate_info - calls
	.word	0
	.word	0
	.word	fn_reset - calls
	.word	fn_features - calls
calls_end:

fn_version:
	ldr	r0, =VERSION_1_1
	bx	lr

fn_migrate_info:
	mov	r0, #NO_MIGRATION
	bx	lr

fn_features:
	ldr	r2, =FN_VERSION
	sub	r1, r1, r2
	cmp	r1, #(calls_end - calls) / 4
	bxhs	lr
	adr	r2, calls
	ldr	r1, [r2, r1, lsl #2]
	cmp	r1, #0
	movne	r0, #0
	bx	lr

/* r1 a core's affinity: its state in r7, or back to the caller with an error */
find_core:
	mvn	r0, #-INVALID_PARAMETERS - 1
	bic	r1, r1, #0xFF000000
	cmp	r1, #CORES
	bxhs	r8
	adrl	r7, cores
	add	r7, r7, r1, lsl #4
	bx	lr

fn_affinity_info:
	mov	r8, lr
	bl	find_core
	cmp	r2, #0
	ldreq	r0, [r7]
	bx	r8

/* r2 the address, r3 its r0 */
fn_cpu_on:
	mov	r8, lr
	bl	find_core
	and	r4, r1, #CORES - 1
	ldr	r1, [r7]
	cmp	r1, #CORE_ON
	mvneq	r0, #-ALREADY_ON - 1
	bxeq	r8
	cmp	r1, #CORE_PENDING
	mvneq	r0, #-ON_PENDING - 1
	bxeq	r8
	str	r2, [r7, #4]
	str	r3, [r7, #8]
	dsb
	mov	r0, #CORE_PENDING
	str	r0, [r7]
	dsb
	ldr	r1, =CORE_START
	mov	r2, #CORE_WAKE
	lsl	r3, r4, #1
	lsl	r2, r2, r3
1:	strh	r2, [r1, #8]
	ldrh	r0, [r1, #8]
	cmp	r0, r2
	bne	1b
	dsb
	sev
	mov	r0, #0
	bx	r8

/* the core leaves with its cache empty and out of coherency, then waits as after a reset */
fn_cpu_off:
	mrc	p15, 0, r0, c1, c0, 0
	bic	r0, r0, #4
	mcr	p15, 0, r0, c1, c0, 0
	isb
	mov	r0, #0
	mcr	p15, 2, r0, c0, c0, 0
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
	mcr	p15, 0, r0, c7, c14, 2
	subs	r6, r6, #1
	bpl	2b
	subs	r4, r4, #1
	bpl	1b
	clrex
	dsb
	mrc	p15, 0, r0, c1, c0, 1
	bic	r0, r0, #0x40
	mcr	p15, 0, r0, c1, c0, 1
	isb
	dsb
	ldr	r1, =GICC
	mov	r0, #GICC_NO_BYPASS
	str	r0, [r1]
	mrc	p15, 0, r4, c0, c0, 5
	and	r4, r4, #CORES - 1
	adrl	r7, cores
	add	r7, r7, r4, lsl #4
	mov	r0, #CORE_OFF
	str	r0, [r7]
	dsb
	b	psci_warm

fn_reset:
	ldr	r1, =PM_POR
	ldrh	r0, [r1]
	orr	r0, r0, #1
	strh	r0, [r1]
	ldr	r1, =WDT_CLEAR
	ldrh	r0, [r1]
	orr	r0, r0, #1
	strh	r0, [r1]
	ldr	r1, =CHIP_REVISION
	ldrh	r0, [r1]
	lsr	r0, r0, #8
	cmp	r0, #1
	bhi	1f
	ldr	r1, =FLASH_RESET
	ldrh	r0, [r1]
	orr	r0, r0, #2
	strh	r0, [r1]
	ldrh	r0, [r1]
	bic	r0, r0, #4
	strh	r0, [r1]
	ldrh	r0, [r1]
	orr	r0, r0, #8
	strh	r0, [r1]
1:	mov	r2, #0x10000
2:	subs	r2, r2, #1
	bne	2b
	ldr	r1, =CHIP_RESET
	mov	r0, #CHIP_RESET_KEY
	strb	r0, [r1]
	dsb
	b	1b

	.ltorg

/* state, address, r0 */
	.balign	16
cores:
	.word	CORE_ON, 0, 0, 0
	.word	CORE_OFF, 0, 0, 0
stacks:
	.space	CORES * STACK_SIZE
psci_image_end:

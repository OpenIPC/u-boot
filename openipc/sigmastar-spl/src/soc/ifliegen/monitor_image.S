/* SPDX-License-Identifier: GPL-2.0-or-later */
	.section .rodata.monitor, "a"
	.globl	monitor_image, monitor_image_end
	.balign	4
monitor_image:
	.incbin	"secure.bin"
monitor_image_end:

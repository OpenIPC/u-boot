/* SPDX-License-Identifier: GPL-2.0-or-later */
ENTRY(_start)
SECTIONS
{
	. = SPL_BASE;
	.text : { *(.head) *(.text*) *(.rodata*) }
	.data : ALIGN(4) { *(.data*) . = ALIGN(16); __data_end = .; }
	.bss : ALIGN(4) { __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; }
	__stack_top = 0x10008000;
	ASSERT(__data_end <= SPL_BASE + SPL_MAX, "larger than the vendor's first stage")
	ASSERT(__bss_end <= SPL_BASE + SPL_RAM, "past the SRAM the vendor's first stage uses")
	/DISCARD/ : { *(.comment) *(.ARM.*) *(.note*) }
}

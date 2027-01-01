/* SPDX-License-Identifier: GPL-2.0+ */
OUTPUT_FORMAT("elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(reset)
SECTIONS
{
	. = 0;
	.text : { KEEP(*(.vectors)) *(.text*) *(.rodata*) *(.data*) . = ALIGN(4); }
	.bss (NOLOAD) : {
		__bss_start = .;
		*(.bss*) *(COMMON)
		. = ALIGN(4);
		__bss_end = .;
	}
	__stack_top = 0x27f0;
	ASSERT(__bss_end <= 0x2000, "no room for the stack")
	/DISCARD/ : { *(.comment) *(.ARM.*) *(.note*) }
}

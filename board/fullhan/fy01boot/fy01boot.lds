/* SPDX-License-Identifier: GPL-2.0+ */
/* The ROM loads the image to 0x38B00000, its header first */
ENTRY(_start)
SECTIONS
{
	. = 0x38B00100;
	.text : { *(.text.start) *(.text*) }
	.rodata : { *(.rodata*) }
	.data : { *(.data*) }
	. = ALIGN(4);
	__image_end = .;
	.bss (NOLOAD) : {
		__bss_start = .;
		*(.bss*) *(COMMON)
		. = ALIGN(4);
		__bss_end = .;
	}
	/* The vendor's stack, clear of the 32 KiB an image may have */
	__stack_top = 0x38B17800;
	/DISCARD/ : { *(.ARM.*) *(.comment) *(.note*) }
}
ASSERT(__image_end <= 0x38B08000, "the first stage does not fit before U-Boot")

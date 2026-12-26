ENTRY(_start)
SECTIONS
{
	. = 0xA0000000;
	.text : { *(.head) *(.text .text.[!k]*) KEEP(*(.text.keep)) *(.rodata*) }
	.data : ALIGN(4) { *(.data*) . = ALIGN(16); __data_end = .; }
	. = MAX(., 0xA0000000 + IPL_LEAST) + TRAILER_ROOM;
	.bss : ALIGN(4) { __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; }
	__stack_top = 0xA0000000 + STACK_TOP;
	ASSERT(__data_end <= 0xA0000000 + IPL_LIMIT, "the image is too big for its place in flash")
	ASSERT(__bss_end <= 0xA0000000 + VAR_LIMIT, "variables reach the boot times or the stack")
	/DISCARD/ : { *(.comment) *(.ARM.*) *(.note*) }
}

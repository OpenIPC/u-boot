OUTPUT_ARCH(arm)
ENTRY(_start)

SECTIONS
{
	. = 0x48000000;
	.text : { *(.text.start) *(.text*) *(.rodata*) *(.data*) }
	.bss : { *(.bss*) *(COMMON) }
	ASSERT(SIZEOF(.bss) == 0, "the first stage has no bss")
	ASSERT(. <= 0x48001000, "the first stage is over 4 KiB")
	/DISCARD/ : { *(.ARM*) *(.comment) *(.note*) }
}

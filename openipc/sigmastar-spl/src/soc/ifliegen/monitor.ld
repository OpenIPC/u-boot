ENTRY(_start)
SECTIONS
{
	. = 0;
	.image : {
		_start = .;
		*(.text.psci)
		*(.text* .rodata*)
		. = ALIGN(4);
		sleep_start = .;
		*(.sleep.first)
		*(.sleep.text)
		*(.sleep*)
		. = ALIGN(4);
		sleep_end = .;
		*(.data* .bss* COMMON)
		. = ALIGN(16);
	}
	.got : { *(.got* .rel*) }
	ASSERT(SIZEOF(.got) == 0, "the monitor has to be position independent")
	ASSERT(SIZEOF(.image) <= 0x20000, "the monitor is too big")
	/DISCARD/ : { *(.comment) *(.ARM.*) *(.note*) }
}

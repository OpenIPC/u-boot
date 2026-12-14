
OUTPUT_FORMAT("elf32-littlearm", "elf32-littlearm", "elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(_start)
SECTIONS
{
	. = 0x00000000;

	. = ALIGN(4);
	.text	:
	{
		start.o	(.text)
		ddr_training_impl.o (.text)
		ddr_training_ctl.o (.text)
		ddr_training_boot.o (.text)
		ddr_training_custom.o (.text)
		chip.o (.text)
		timer.o (.text)
		lowlevel_init_v300.o (.text)
		reg_init.o (.text)
		__uart_stage_end = .;
		uart.o (.text)
		*(.text.hi3536e)
		*(.text)
	}
	ASSERT(__uart_stage_end - ADDR(.text) <= 0x5000, "first stage past 0x5000: a 0x5000-byte BootROM UART load would cut it")
	__text_end = .;

	. = ALIGN(4);
	.image : { *(.image) }

	. = ALIGN(4);
	.rodata : { *(SORT_BY_ALIGNMENT(SORT_BY_NAME(.rodata*))) }

	. = ALIGN(4);
	.data : { *(.data) }

	. = ALIGN(4);
	.got : { *(.got) }

	. = ALIGN(4);
	__bss_start = .;
	.bss : { *(.bss) }
	_end = .;
}

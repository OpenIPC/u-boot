ENTRY(_start)
SECTIONS
{
	. = 0xA0000000;
	.text : { *(.head) *(EXCLUDE_FILE(*handoff.o *otp.o *smp.o) .text EXCLUDE_FILE(*handoff.o *otp.o *smp.o) .text.[!k]*) KEEP(*(.text.keep)) *(EXCLUDE_FILE(*handoff.o *otp.o *smp.o) .rodata*) }
	.data : ALIGN(4) { *(.data*) . = ALIGN(16); __data_end = .; }
	.monitor 0x20000400 : AT(__data_end) {
		__monitor_start = .;
		KEEP(*handoff.o(.text)) *smp.o(.text* .rodata*) *otp.o(.text* .rodata*)
		. = ALIGN(16);
		__monitor_end = .;
	}
	__monitor_load = LOADADDR(.monitor);
	__image_end = __monitor_load + SIZEOF(.monitor);
	. = MAX(__image_end, 0xA0000000 + IPL_LEAST) + TRAILER_ROOM + (DEFINED(gpio_room) ? gpio_room : 0);
	.bss : ALIGN(4) { __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; }
	__stack_top = 0xA0000000 + STACK_TOP;
	ASSERT(__monitor_end <= 0x20000400 + MONITOR_ROOM, "the monitor is too big")
	ASSERT(__image_end <= 0xA0000000 + IPL_LIMIT, "the image is too big for its place in flash")
	ASSERT(__bss_end <= 0xA0000000 + VAR_LIMIT, "variables reach the boot times or the stack")
	/DISCARD/ : { *(.comment) *(.ARM.*) *(.note*) }
}

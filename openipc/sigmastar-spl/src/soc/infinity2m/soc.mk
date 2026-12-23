STORAGE := NAND SD
SOC_OBJS := init.o soc.o trim.o ddr.o flash.o
OBJS += start.o cpu.o nor_window.o nor_quad.o parts_mxp.o auth.o
HEADER := --header sum32
IPL_LIMIT := 0x9000
VAR_LIMIT := 0xA000
STACK_TOP := 0xF000
CPU_FLAGS := -march=armv7-a -mrestrict-it

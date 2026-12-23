STORAGE := NAND SD
SOC_OBJS := init.o soc.o ddr.o tables.o flash.o resume.o
OBJS += start.o cpu.o nor_window.o parts_mxp.o auth.o
HEADER := --header sum32
CPU_FLAGS := -mcpu=cortex-a7

# the code is infinity6b0's, but for what is here
vpath %.c src/soc/infinity6 src/soc/infinity6b0
vpath %.S src/soc/infinity6b0
STORAGE := NAND SD
SOC_OBJS := init.o soc.o ddr.o tables.o flash.o resume.o
OBJS += start.o cpu.o nor_window.o parts_mxp.o auth.o
HEADER := --header sum32
CPU_FLAGS := -mcpu=cortex-a7
.DEFAULT_GOAL := $(OUT)/ipl.bin
$(addprefix $(OUT)/,$(OBJS) $(SOC_OBJS)): $(wildcard src/soc/infinity6b0/*.h)

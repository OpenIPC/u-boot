# SPDX-License-Identifier: GPL-2.0+
# FY01's first stage: not part of U-Boot's make, build.sh runs this
#   make -C board/fullhan/fy01boot O=<dir> CROSS_COMPILE=...
O ?= .
CC := $(CROSS_COMPILE)gcc
CFLAGS := -Os -march=armv7-a -mthumb -msoft-float -mfloat-abi=soft \
	-ffreestanding -fno-builtin -fno-common -fno-pic -fno-stack-protector \
	-fno-asynchronous-unwind-tables -mno-unaligned-access \
	-fno-tree-loop-distribute-patterns \
	-ffunction-sections -fdata-sections -Wall -Wextra -Werror -I.
LDFLAGS := -nostdlib -static -no-pie -Wl,--gc-sections -Wl,--build-id=none \
	-Wl,-z,max-page-size=4096 -Wl,--no-warn-rwx-segments
OBJS := $(O)/head.o $(O)/main.o $(O)/flash.o

$(O)/fy01boot.bin: $(O)/fy01boot.elf
	$(CROSS_COMPILE)objcopy -O binary $< $@

$(O)/fy01boot.elf: $(OBJS) fy01boot.lds
	$(CC) $(LDFLAGS) -T fy01boot.lds -o $@ $(OBJS)

$(O)/head.o: head.S ddr.fw
	$(CC) $(CFLAGS) -marm -Wa,-I. -c -o $@ $<

$(O)/main.o: main.c ddr.h fy01boot.h
	$(CC) $(CFLAGS) -c -o $@ $<

# The parts are the shared layer's, which build.sh has laid over the tree
$(O)/flash.o: flash.c fy01boot.h ../../../include/openipc-spinand.h
	$(CC) $(CFLAGS) -c -o $@ $<

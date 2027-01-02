# SPDX-License-Identifier: GPL-2.0+
# FY01's first stage: not part of U-Boot's make, build.sh runs this
#   make -C board/fullhan/fy01boot O=<dir> CROSS_COMPILE=...
O ?= .
CC := $(CROSS_COMPILE)gcc
HOSTCC ?= gcc
CFLAGS := -Os -march=armv7-a -mthumb -msoft-float -mfloat-abi=soft \
	-ffreestanding -fno-builtin -fno-common -fno-pic -fno-stack-protector \
	-fno-asynchronous-unwind-tables -mno-unaligned-access \
	-fno-tree-loop-distribute-patterns \
	-ffunction-sections -fdata-sections -Wall -Wextra -Werror -I.
LDFLAGS := -nostdlib -static -no-pie -Wl,--gc-sections -Wl,--build-id=none \
	-Wl,-z,max-page-size=4096 -Wl,--no-warn-rwx-segments

ifeq ($(FY01_DDRFW),source)
DDRFW := $(O)/ddrfw.bin
DDRFW_MS := 1000
else ifneq ($(filter-out sdk,$(FY01_DDRFW)),)
$(error FY01_DDRFW is sdk or source, not $(FY01_DDRFW))
else
DDRFW := ddr.fw
DDRFW_MS := 500
endif
M0FLAGS := $(filter-out -march=% -mno-unaligned-access -I.,$(CFLAGS)) \
	-mcpu=cortex-m0

OBJS := $(O)/head.o $(O)/main.o $(O)/flash.o

$(O)/fy01boot.bin: $(O)/fy01boot.elf
	$(CROSS_COMPILE)objcopy -O binary $< $@

$(O)/fy01boot.elf: $(OBJS) fy01boot.lds
	$(CC) $(LDFLAGS) -T fy01boot.lds -o $@ $(OBJS)

$(O)/ddrfw.sel: FORCE
	@echo $(DDRFW) | cmp -s - $@ || echo $(DDRFW) > $@

$(O)/head.o: head.S $(DDRFW) $(O)/ddrfw.sel
	$(CC) $(CFLAGS) -marm -DDDRFW='"$(DDRFW)"' -c -o $@ $<

$(O)/ddrfw.bin: $(O)/ddrfw.elf
	$(CROSS_COMPILE)objcopy -O binary $< $@

$(O)/ddrfw.elf: ddrfw/start.S ddrfw/ddrfw.c ddrfw/ddrfw.lds
	$(CC) $(M0FLAGS) $(LDFLAGS) -T ddrfw/ddrfw.lds -o $@ \
		ddrfw/start.S ddrfw/ddrfw.c

$(O)/main.o: main.c ddr.h fy01boot.h $(O)/ddrfw.sel
	$(CC) $(CFLAGS) -DDDRFW_MS=$(DDRFW_MS) -c -o $@ $<

# The parts are the shared layer's, which build.sh has laid over the tree
$(O)/flash.o: flash.c fy01boot.h ../../../include/openipc-spinand.h
	$(CC) $(CFLAGS) -c -o $@ $<

RUNS ?= 600
$(O)/ddrfw-check: ddrfw/check.c
	$(HOSTCC) -O2 -Wall -Wextra -o $@ $<

check: $(O)/ddrfw-check $(O)/ddrfw.bin
	$(O)/ddrfw-check ddr.fw $(O)/ddrfw.bin $(RUNS)

.PHONY: check FORCE

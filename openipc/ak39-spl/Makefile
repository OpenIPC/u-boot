# SPDX-License-Identifier: GPL-2.0+
#
# The EV330's first stage: make -C openipc/ak39-spl O=<directory>

CROSS_COMPILE ?= arm-linux-gnueabi-
O ?= .

STAGE_CFLAGS := -marm -march=armv5te -mtune=arm926ej-s -mfloat-abi=soft -Os \
	-ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie \
	-Wall -Wextra
STAGE_LDFLAGS := -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,stage.lds

$(O)/stage.bin: $(O)/stage.elf
	$(CROSS_COMPILE)objcopy -O binary $< $@

$(O)/stage.elf: start.S stage.c stage.lds
	mkdir -p $(O)
	$(CROSS_COMPILE)gcc $(STAGE_CFLAGS) $(STAGE_LDFLAGS) -o $@ start.S stage.c

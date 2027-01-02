# SPDX-License-Identifier: GPL-2.0-or-later
CROSS_COMPILE ?= arm-linux-gnueabi-
OUT ?= build
SOC ?= FH8852V201
ifneq ($(filter FH8852V100 FH8856V100,$(SOC)),)
ARCH := armv6k
SCTLR := 0x00401878
LAYOUT := SPL_BASE=0x10000000,--defsym=SPL_MAX=0x2F00,--defsym=SPL_RAM=0x7000
else
ARCH := armv7-a
SCTLR := 0x1800
LAYOUT := SPL_BASE=0x10008000,--defsym=SPL_MAX=0x3A80,--defsym=SPL_RAM=0x4174
endif
CC := $(CROSS_COMPILE)gcc
VERSION := $(or $(shell TZ=UTC git log -1 --abbrev=11 --date=format-local:"%b %d %Y - %H:%M:%S +0000" --format="g%h (%cd)" 2>/dev/null),unknown)
CFLAGS := -std=gnu11 -Os -Wall -Wextra -Werror -march=$(ARCH) -marm -mfloat-abi=soft \
	  -ffreestanding -fno-pic -fno-stack-protector -fno-tree-loop-distribute-patterns \
	  -mno-unaligned-access -ffunction-sections -DSPL_VERSION='"$(VERSION)"' \
	  -D$(SOC) -DSPL_SOC='"$(SOC)"' -DSPL_SCTLR=$(SCTLR)
LDFLAGS := -nostdlib -static -no-pie -Wl,--gc-sections -Wl,--build-id=none \
	   -Wl,--no-warn-rwx-segments -Wl,--defsym=$(LAYOUT) -Wl,-T,spl.ld -Wl,-Map,$(OUT)/spl.map

$(OUT)/spl.bin: start.S spl.c spl.ld Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(LDFLAGS) start.S spl.c -lgcc -o $(OUT)/spl.elf
	$(CROSS_COMPILE)objcopy -O binary $(OUT)/spl.elf $@

clean:
	rm -rf $(OUT)

.PHONY: clean

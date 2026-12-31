# SPDX-License-Identifier: GPL-2.0-or-later
CROSS_COMPILE ?= arm-linux-gnueabi-
OUT ?= build
SOC ?= FH8852V201
CC := $(CROSS_COMPILE)gcc
VERSION := $(or $(shell TZ=UTC git log -1 --abbrev=11 --date=format-local:"%b %d %Y - %H:%M:%S +0000" --format="g%h (%cd)" 2>/dev/null),unknown)
CFLAGS := -std=gnu11 -Os -Wall -Wextra -Werror -march=armv7-a -marm -mfloat-abi=soft \
	  -ffreestanding -fno-pic -fno-stack-protector -fno-tree-loop-distribute-patterns \
	  -mno-unaligned-access -ffunction-sections -DSPL_VERSION='"$(VERSION)"' \
	  -D$(SOC) -DSPL_SOC='"$(SOC)"'
LDFLAGS := -nostdlib -static -no-pie -Wl,--gc-sections -Wl,--build-id=none \
	   -Wl,--no-warn-rwx-segments -Wl,-T,spl.ld -Wl,-Map,$(OUT)/spl.map

$(OUT)/spl.bin: start.S spl.c spl.ld Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(LDFLAGS) start.S spl.c -lgcc -o $(OUT)/spl.elf
	$(CROSS_COMPILE)objcopy -O binary $(OUT)/spl.elf $@

clean:
	rm -rf $(OUT)

.PHONY: clean

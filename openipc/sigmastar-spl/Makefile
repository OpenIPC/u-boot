CROSS_COMPILE ?= arm-linux-gnueabihf-
CC := $(CROSS_COMPILE)gcc
Q := $(if $(V),,@)
SOC ?= infinity6c
CONFIG ?=
KEY ?=

FAMILIES := $(notdir $(patsubst %/,%,$(dir $(wildcard src/soc/*/soc.mk))))
include $(wildcard src/soc/*/parts.mk)
FAMILY := $(firstword $(foreach f,$(FAMILIES),$(if $(filter $(SOC),$(f) $($(f))),$(f))))
ifeq ($(FAMILY),)
$(error SOC=$(SOC) is not known, see src/soc/*/parts.mk)
endif

OUT ?= build/$(SOC)
SOC_DIR := src/soc/$(FAMILY)
OBJS := boot.o load.o uimage.o cust.o libc.o console.o bus.o log.o uart.o inflate.o \
	xz_crc32.o xz_crc64.o xz_dec_lzma2.o xz_dec_stream.o
CPU_FLAGS := -march=armv7-a
LDSCRIPT := src/cpu/ipl.ld
# the image's end, the variables' end and the stack, from 0xA0000000
IPL_LIMIT := 0x9000
VAR_LIMIT := 0xF000
STACK_TOP := 0x18000
# for the key and the signature behind the image, and for code that runs in DRAM
TRAILER_ROOM := 0x110
MONITOR_ROOM := 0
# the smallest vendor IPL of the die: ours is filled up to it
IPL_LEAST := 0
include $(SOC_DIR)/soc.mk
VARIANT := $(strip $(SOC_CONFIG_$(SOC)))
VERSION := $(or $(shell TZ=UTC git log -1 --abbrev=11 --date=format-local:"%b %d %Y - %H:%M:%S +0000" --format="g%h (%cd)" 2>/dev/null),unknown)

asked = $(filter $(1)=1 $(1)=2,$(CONFIG))
STORES := $(foreach s,NAND SD EMMC USB,$(if $(call asked,$(s)),$(s)))
ifneq ($(filter-out $(STORAGE),$(STORES)),)
$(error $(FAMILY) has no $(filter-out $(STORAGE),$(STORES)), it has: $(or $(STORAGE),only NOR))
endif
NAND_OBJS := spinand.o nand_cis.o nand_ecc.o parts_pni.o
SD_OBJS := sd_host.o slot_$(FAMILY).o sdmmc.o fat.o
EMMC_OBJS := sd_host.o slot_$(FAMILY).o emmc.o
USB_OBJS := usb.o
OBJS += $(filter-out $(OBJS),$(sort $(foreach s,$(STORES),$($(s)_OBJS))))

ALL := POST_CODES BOOT_TIMES RESET_CAUSE DISABLED_HALT FLASH_TABLE \
       FLASH_TABLE_UPDATE FLASH_STATUS PARTS UART_LOAD INFLATE AUTH \
       CHAIN_CUST EFUSE_SERVICE MONITOR
TRAILER := $(if $(filter AUTH=1,$(CONFIG)),$(if $(KEY),--key $(KEY),--fuse-key))

CFLAGS := -std=gnu11 -Os -Wall -Wextra -Werror $(CPU_FLAGS) -mthumb \
	  -mfloat-abi=soft -ffreestanding -fno-pic -fno-stack-protector \
	  -fno-tree-loop-distribute-patterns -mno-unaligned-access \
	  -ffunction-sections -fdata-sections -Isrc/include -I$(SOC_DIR) \
	  $(addprefix -DCFG_,$(VARIANT) $(CONFIG)) -DSPL_VERSION='"$(VERSION)"'
LDFLAGS := -nostdlib -static -no-pie -Wl,--gc-sections -Wl,--build-id=none \
	   -Wl,--no-warn-rwx-segments -Wl,-T,$(LDSCRIPT) \
	   -Wl,--defsym=IPL_LIMIT=$(IPL_LIMIT),--defsym=VAR_LIMIT=$(VAR_LIMIT),--defsym=STACK_TOP=$(STACK_TOP) \
	   -Wl,--defsym=TRAILER_ROOM=$(TRAILER_ROOM),--defsym=MONITOR_ROOM=$(MONITOR_ROOM),--defsym=IPL_LEAST=$(IPL_LEAST) -Wl,-Map,$(OUT)/ipl.map
OBJECTS := $(addprefix $(OUT)/,$(OBJS) $(SOC_OBJS))
HEADERS := $(OUT)/config $(wildcard src/include/*.h $(SOC_DIR)/*.h) Makefile $(SOC_DIR)/soc.mk

vpath %.c $(SOC_DIR) src/common src/cpu src/store
vpath %.S $(SOC_DIR) src/cpu

$(OUT)/ipl.bin: $(OUT)/ipl.elf tools/mkipl.py
	$(Q)$(CROSS_COMPILE)objcopy -O binary $< $(OUT)/ipl.raw
	$(Q)python3 tools/mkipl.py $(OUT)/ipl.raw $@ --family $(FAMILY) --least $(IPL_LEAST) $(HEADER) $(TRAILER)

$(OUT)/ipl.elf: $(OBJECTS) $(LDSCRIPT) $(OUT)/config
	$(Q)$(CC) $(CFLAGS) $(LDFLAGS) $(OBJECTS) -o $@

$(OUT)/xz_%.o: xz/xz_%.c xz/xz_config.h Makefile $(OUT)/config | $(OUT)
	$(Q)$(CC) $(CFLAGS) -Wno-sign-compare -c $< -o $@

$(OUT)/%.o: %.c $(HEADERS) | $(OUT)
	$(Q)$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/%.o: %.S $(HEADERS) | $(OUT)
	$(Q)$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/secure_%.o: %.c $(HEADERS) | $(OUT)
	$(Q)$(CC) $(CFLAGS) -fpie -c $< -o $@

$(OUT)/secure_%.o: %.S $(HEADERS) | $(OUT)
	$(Q)$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/secure.elf: $(addprefix $(OUT)/secure_,$(SECURE_OBJS)) $(SOC_DIR)/monitor.ld
	$(Q)$(CC) $(CFLAGS) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--no-warn-rwx-segments \
		-Wl,--pic-veneer,-T,$(SOC_DIR)/monitor.ld $(filter %.o,$^) -o $@

$(OUT)/secure.bin: $(OUT)/secure.elf
	$(Q)$(CROSS_COMPILE)objcopy -O binary $< $@

$(OUT)/monitor_image.o: monitor_image.S $(OUT)/secure.bin
	$(Q)$(CC) $(CFLAGS) -Wa,-I$(OUT) -c $< -o $@

$(OUT)/config: FORCE | $(OUT)
	$(Q)echo '$(SOC) $(CONFIG) $(VERSION)' | cmp -s - $@ || echo '$(SOC) $(CONFIG) $(VERSION)' > $@

$(OUT):
	$(Q)mkdir -p $@

everything:
	$(Q)$(MAKE) --no-print-directory OUT=$(OUT)/everything CONFIG='$(ALL:%=%=1) $(filter TFA=1,$(CONFIG))'

nochain:
	$(Q)$(MAKE) --no-print-directory OUT=$(OUT)/nochain CONFIG='$(filter-out CHAIN_CUST=1,$(ALL:%=%=1)) $(filter TFA=1,$(CONFIG))'

all:
	$(Q)set -e; for s in $(foreach f,$(FAMILIES),$($(f))); do $(MAKE) --no-print-directory SOC=$$s OUT=$(if $(filter command,$(origin OUT)),$(OUT),build)/$$s; done

# U-Boot and openipl in one image: make image SOC=ssc338q UBOOT_DIR=../..
# or, with a U-Boot that is already built: make image SOC=ssc338q UBOOT=u-boot.bin
UBOOT_CROSS ?= arm-linux-gnueabi-
UBOOT ?= $(OUT)/u-boot/u-boot.bin
TFA ?= $(if $(filter TFA=1,$(CONFIG)),$(if $(UBOOT_DIR),$(wildcard $(UBOOT_DIR)/openipc/$(FAMILY)-tf-a.bin)))
FRAGMENTS := openipc_config $(FAMILY)_config $(SOC)_config common.config

image: $(OUT)/ipl.bin $(UBOOT)
	$(Q)python3 tools/mkboot.py --soc $(FAMILY) --ipl $< --uboot $(UBOOT) \
		$(if $(TFA),--tfa $(TFA)) --out $(OUT)/boot.bin

# openipl in an image that has the vendor's stages: make replace SOC=ssc338q STOCK=stock.bin
IMAGE ?= $(OUT)/boot.bin

replace: $(OUT)/ipl.bin
	$(Q)python3 tools/mkboot.py --soc $(FAMILY) --ipl $< --into $(or $(STOCK),$(error STOCK= names the image to change)) \
		$(if $(filter TFA=1,$(CONFIG)),--keep-tfa) --out $(IMAGE)

$(OUT)/u-boot/u-boot.bin: FORCE | $(OUT)
	$(Q)test -f "$(UBOOT_DIR)/openipc/$(SOC)_config" || \
		{ echo "UBOOT_DIR has no openipc/$(SOC)_config"; exit 1; }
	$(Q)mkdir -p $(@D)
	$(Q)cat $(wildcard $(addprefix $(UBOOT_DIR)/openipc/,$(FRAGMENTS))) > $(@D)/.config
	$(Q)env -u MAKEFLAGS -u MFLAGS -u MAKEOVERRIDES $(MAKE) -C $(UBOOT_DIR) O=$(abspath $(@D)) ARCH=arm \
		CROSS_COMPILE=$(UBOOT_CROSS) olddefconfig </dev/null >$(@D)/build.log
	$(Q)env -u MAKEFLAGS -u MFLAGS -u MAKEOVERRIDES $(MAKE) -C $(UBOOT_DIR) O=$(abspath $(@D)) ARCH=arm \
		CROSS_COMPILE=$(UBOOT_CROSS) -j$(or $(JOBS),8) </dev/null >>$(@D)/build.log 2>&1 || \
		{ tail -n 20 $(@D)/build.log; exit 1; }

clean:
	rm -rf build

.PHONY: all clean everything image replace nochain FORCE

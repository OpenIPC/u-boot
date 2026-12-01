################################################################################
# Boot0 (mini-boot) for Hi3536DV100, ARMv7-a
################################################################################
PWD                = $(shell pwd)
HW_CROSS_COMPILE   = $(CROSS_COMPILE)
BOOT_TOPDIR       ?= $(PWD)/../../../../../../
BOOT_OUTDIR       ?= $(BOOT_TOPDIR)
LZMA              ?= lzma -fkzc -7
SOC               ?= hi3536dv100
TEXTBASE          ?= 0x88300000

CC       := $(HW_CROSS_COMPILE)gcc
LD       := $(HW_CROSS_COMPILE)ld
OBJCOPY  := $(HW_CROSS_COMPILE)objcopy
OBJDUMP  := $(HW_CROSS_COMPILE)objdump

################################################################################
BOOT     := u-boot-$(SOC)

# The first stage does what the vendor's include/configs/hi3536dv100.h has it do
# after the register table (start_ddr_training() in lowlevel_init_v300.c):
# SVB, the PHY's hardware training, the software DDR training, DDR
# scrambling and the DMC's 0x401. Only here: DDR_TRAINING_V2 is also the
# main U-Boot's training command, which stays off.
FIRST_STAGE := -DCONFIG_SVB_ENABLE -DCONFIG_DDR_TRAINING_V2

CFLAGS   := -O2 -g -fno-builtin -ffreestanding \
	-D__KERNEL__ -DTEXT_BASE=$(TEXTBASE) $(FIRST_STAGE) \
	-I$(BOOT_TOPDIR)/include \
	-I$(BOOT_OUTDIR)/include \
	-I$(BOOT_TOPDIR)/arch/arm/include \
	-I$(BOOT_TOPDIR)/arch/arm/cpu/armv7/$(SOC) \
	-I$(BOOT_TOPDIR)/arch/arm/cpu/armv7/$(SOC)/hw_compressed \
	-fno-pic -fno-common -ffixed-r8 \
	-pipe -march=armv7-a -marm -mno-thumb-interwork -mabi=aapcs-linux \
	-mno-unaligned-access -msoft-float -fno-aggressive-loop-optimizations \
	-Wall -Wstrict-prototypes -fno-stack-protector \
	-D__LINUX_ARM_ARCH__=7 -D__ARM__ -DCONFIG_ARM \
	-include $(BOOT_TOPDIR)/include/linux/kconfig.h \
	-fno-strict-aliasing

UBOOT_Z_LDS := mini-boot.lds

################################################################################
START := start.o
COBJS := uart.o chip.o timer.o lowlevel_init_v300.o reg_init.o \
	ddr_training_impl.o ddr_training_ctl.o ddr_training_boot.o \
	ddr_training_custom.o startup.o div0.o _divsi3.o _udivsi3.o image_data.o

SSRC  := arch/arm/cpu/armv7/$(SOC)/start.S \
	arch/arm/cpu/armv7/$(SOC)/uart.S \
	arch/arm/cpu/armv7/$(SOC)/chip.c \
	arch/arm/cpu/armv7/$(SOC)/lowlevel_init_v300.c \
	arch/arm/cpu/armv7/$(SOC)/reg_init.c \
	arch/arm/cpu/armv7/$(SOC)/hw_compressed/timer.c \
	arch/arm/cpu/armv7/$(SOC)/hw_compressed/startup.c \
	arch/arm/cpu/armv7/$(SOC)/hw_compressed/ddr_training_impl.c \
	arch/arm/cpu/armv7/$(SOC)/hw_compressed/ddr_training_ctl.c \
	arch/arm/cpu/armv7/$(SOC)/hw_compressed/ddr_training_boot.c \
	arch/arm/cpu/armv7/$(SOC)/hw_compressed/ddr_training_custom.c \
	arch/arm/cpu/armv7/$(SOC)/hw_compressed/ddr_training_impl.h \
	arch/arm/cpu/armv7/$(SOC)/hw_compressed/ddr_training_custom.h \
	arch/arm/cpu/armv7/$(SOC)/hw_compressed/ddr_training_internal_config.h \
	arch/arm/cpu/armv7/$(SOC)/hw_compressed/image_data.S \
	arch/arm/cpu/armv7/$(SOC)/hw_compressed/div0.c \
	arch/arm/cpu/armv7/$(SOC)/hw_compressed/_divsi3.S \
	arch/arm/cpu/armv7/$(SOC)/hw_compressed/_udivsi3.S \

SRC := $(notdir $(SSRC))

REG := $(wildcard *.reg .reg)
IMAGE_DATA_Z := image_data.lzma

# reg_info is spliced at offset 64 padded to a 4K boundary; the U-Boot code
# must stay at its linked offset, so the skip depends on the reg_info size.
REG_SIZE := $(shell stat -c%s $(REG) 2>/dev/null || echo 4096)
REG_PAD  := $(shell echo $$(( ($(REG_SIZE) + 4095) / 4096 * 4096 )))
REG_SKIP := $(shell echo $$(( 64 + $(REG_PAD) )))

################################################################################
.PHONY: all $(BOOT).bin
all: $(BOOT).bin
$(BOOT).bin: $(BOOT).tmp regfile
	$(Q)dd if=$(BOOT).tmp of=./tmp1 bs=1 count=64 2>/dev/null
	$(Q)dd if=$(REG) of=./tmp2 bs=4096 conv=sync 2>/dev/null
	$(Q)dd if=$(BOOT).tmp of=./tmp3 bs=1 skip=$(REG_SKIP) 2>/dev/null
	$(Q)cat tmp1 tmp2 tmp3 > $(BOOT).bin
	$(Q)rm -f tmp1 tmp2 tmp3
	$(Q)chmod 754 $(BOOT).bin
	$(Q)cp -fv $@ $(BOOT_OUTDIR)
	$(Q)echo $(BOOT).bin is Ready.

$(BOOT).tmp: $(BOOT).elf
	$(OBJCOPY) -O srec $< $(BOOT).srec
	$(OBJCOPY) -j .text -O binary $< $(BOOT).text
	$(OBJCOPY) --gap-fill=0xff -O binary $< $@

$(BOOT).elf: $(IMAGE_DATA_Z) $(SRC) $(START) $(COBJS)
	$(LD) -Bstatic -T $(UBOOT_Z_LDS) -Ttext $(TEXTBASE) $(START) \
		$(COBJS) -Map $(BOOT).map -o $@
	$(OBJDUMP) -d $@ > $@.asm

.PHONY: regfile
regfile:
	@if [ "$(words $(REG))" = "0" ]; then ( \
		echo '***' Need '.reg' or '*.reg' file in directory $(PWD); \
		exit 1; \
	) fi
	@if [ "$(words $(REG))" != "1" ]; then ( \
		echo '***' Found multi '.reg' or '*.reg' file in directory $(PWD); \
		echo '***' Files: $(notdir $(REG)); \
		exit 1; \
	) fi

################################################################################
$(START): start.S
	$(CC) -D__ASSEMBLY__ $(CFLAGS) -o $@ $< -c

$(IMAGE_DATA_Z): $(BINIMAGE)
	$(LZMA) $< > $@

%.o: %.c
	$(CC) $(CFLAGS) -Wall -Wstrict-prototypes \
		-fno-stack-protector -o $@ $< -c

%.o: %.S
	$(CC) -D__ASSEMBLY__ $(CFLAGS) -o $@ $< -c

image_data.o: image_data.S $(IMAGE_DATA_Z)
	$(CC) -D__ASSEMBLY__ $(CFLAGS) -o $@ $< -c

#############################################################################
$(SRC):
	ln -sf $(BOOT_TOPDIR)/$(filter %/$@,$(SSRC)) $@

TMPS := $(COBJS) $(START) $(SRC) \
	$(BOOT).map $(BOOT).elf $(BOOT).elf.asm $(BOOT).srec $(BOOT).bin $(BOOT).text $(BOOT).tmp \
	$(IMAGE_DATA_Z)

clean:
	-rm -f $(TMPS)
	-rm -f $(REG)

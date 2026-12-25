IPL_LEAST := 22368
STORAGE := NAND SD EMMC USB
SOC_OBJS := init.o soc.o ddr.o train.o flash.o otp.o \
	fastboot.o jump.o lz4.o
OBJS += start.o cpu.o gic.o monitor.o nor.o parts_cis.o auth.o
HEADER := --header crc16
ifneq ($(filter NAND=1,$(CONFIG)),)
OBJS := $(filter-out nor.o parts_cis.o,$(OBJS)) nand_write.o
endif

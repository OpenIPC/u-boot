IPL_LEAST := 21808
STORAGE := NAND SD EMMC USB
SOC_OBJS := init.o soc.o ddr.o resume.o flash.o tz.o
OBJS += cpu.o start.o nor.o parts_cis.o auth_pss.o
SOC_OBJS += $(if $(filter TFA=1,$(CONFIG)),,monitor_image.o)
SECURE_OBJS := psci.o monitor.o otp.o sleep.o
SOC_OBJS += $(if $(filter FAST_BOOT=%,$(CONFIG)),fastboot.o jump.o)
SOC_OBJS += $(if $(filter AB_SLOTS=1,$(CONFIG)),slots.o)
SOC_OBJS += $(if $(filter LZ4=1,$(CONFIG)),lz4.o)
HEADER := --header crc16
CPU_FLAGS := -mcpu=cortex-a7 -mrestrict-it
IPL_LIMIT := 0xC000
TRAILER_ROOM := 0x210

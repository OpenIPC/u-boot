IPL_LEAST := 29312
STORAGE := NAND SD EMMC USB
SOC_OBJS := init.o soc.o ddr.o ddr3.o ddr4.o lpddr4x.o train.o train_lp4.o flash.o smp.o handoff.o otp.o
OBJS += start.o cpu.o gic.o nor.o parts_cis.o auth_pss.o
OBJS += $(if $(filter OPTEE=1,$(CONFIG)),tee.o)
OBJS += $(if $(filter AB_SLOTS=1,$(CONFIG)),slots.o)
OBJS += $(if $(filter OVERDRIVE=1,$(CONFIG)),overdrive.o)
OBJS += $(if $(filter RESUME=1,$(CONFIG)),resume.o)
OBJS += $(if $(filter FAST_BOOT=%,$(CONFIG)),systems.o)
OBJS += $(if $(filter LZ4=1,$(CONFIG)),lz4.o)
HEADER := --header crc16
CPU_FLAGS := -mcpu=cortex-a7 -mrestrict-it -include src/soc/iford/soc.h
IPL_LIMIT := 0xE000
LDSCRIPT := src/cpu/ipl-monitor.ld
TRAILER_ROOM := 0x210
MONITOR_ROOM := 0xE00
SOC_CONFIG_ssc029a := DRAM=4
SOC_CONFIG_iford-lpddr4x := DRAM=5

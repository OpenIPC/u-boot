A55 := src/soc/infinity7/a55
OBJS += start.o cpu.o auth.o ddrc.o dram.o trim.o serial.o source.o bootpart.o \
	bl31.o smc.o otp.o emmc.o sd_host.o slot_$(FAMILY).o
HEADER := --header crc16
CPU_FLAGS += -I$(A55)
vpath %.c $(A55)
vpath %.S $(A55)

.DEFAULT_GOAL := $(OUT)/ipl.bin
$(addprefix $(OUT)/,$(OBJS) $(SOC_OBJS)): $(wildcard $(A55)/*.h $(A55)/*.mk)

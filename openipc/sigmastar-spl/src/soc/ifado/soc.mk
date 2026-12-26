IPL_LEAST := 29488
STORAGE := NAND SD
SOC_OBJS := init.o soc.o ddr.o flash.o otp.o handoff.o
OBJS += start.o cpu.o nor.o parts_cis.o auth_pss.o
HEADER := --header crc16
CPU_FLAGS := -mcpu=cortex-a7
IPL_LIMIT := 0x8000
STACK_TOP := 0x15000
LDSCRIPT := src/cpu/ipl-monitor.ld
TRAILER_ROOM := 0x210
MONITOR_ROOM := 0xC00

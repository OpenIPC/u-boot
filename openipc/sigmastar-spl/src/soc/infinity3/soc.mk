STORAGE := SD
SOC_OBJS := init.o soc.o ddr.o train.o resume.o flash.o
OBJS += start.o cpu.o nor_window.o parts_mxp.o auth.o
HEADER := --header sum32
CPU_FLAGS += $(foreach o,BOOT_TIMES UART_LOAD,$(if $(filter $(o)=%,$(CONFIG)),,-DCFG_$(o)=0))
IPL_LIMIT := 0xB000
VAR_LIMIT := 0xC000
STACK_TOP := 0xF000
SOC_CONFIG_msc313e := DDR_TYPE=0x01
SOC_CONFIG_msc318 := DDR_TYPE=0x32

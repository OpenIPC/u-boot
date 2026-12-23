STORAGE := NAND SD EMMC
SOC_OBJS := init.o soc.o trim.o ddr.o resume.o flash.o otp.o
OBJS += start.o cpu.o nor_window.o nor_quad.o parts_mxp.o auth.o
HEADER := --header sum32
IPL_LIMIT := 0xA000

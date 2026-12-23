STORAGE := NAND SD EMMC
SOC_OBJS := init.o soc.o trim.o ddr.o train.o resume.o flash.o otp.o
OBJS += start.o cpu.o gic.o monitor.o nor_window.o nor_quad.o parts_mxp.o auth.o
HEADER := --header crc16 --mark 3
IPL_LIMIT := 0x8000
SOC_CONFIG_mercury6-ddr1866 := DDR_SET=3

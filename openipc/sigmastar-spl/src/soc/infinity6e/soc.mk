STORAGE := NAND SD EMMC
SOC_OBJS := init.o soc.o trim.o ddr.o resume.o flash.o otp.o
OBJS += start.o cpu.o nor_window.o nor_quad.o parts_mxp.o auth.o
HEADER := --header sum32
IPL_LIMIT := 0xA000
# the Anjoy MC800G's own IPL, b4c578d: its board has six layers
SOC_CONFIG_ssc339g := HW_REV=0 DDR_BOARD=1

IPL_LEAST := 20688
STORAGE := EMMC
SOC_OBJS := init.o soc.o ddr.o ddr4_3200.o lpddr4_3733.o fields.o
SOC_CONFIG_infinity7-lpddr4 := DDR_SET=LPDDR4_3733
include src/soc/infinity7/a55/a55.mk

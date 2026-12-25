IPL_LEAST := 23072
STORAGE := EMMC
SOC_OBJS := init.o soc.o ddr.o pm51.o nanya_4g_2666.o nanya_8g_2666.o \
	nanya_16g_3200.o samsung_16g_2666.o fields.o
SOC_CONFIG_pioneer5-nanya-8g := DDR_SET=NANYA_8G_2666
SOC_CONFIG_pioneer5-nanya-16g := DDR_SET=NANYA_16G_3200
SOC_CONFIG_pioneer5-samsung-16g := DDR_SET=SAMSUNG_16G_2666
include src/soc/infinity7/a55/a55.mk

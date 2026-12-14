# SPDX-License-Identifier: GPL-2.0+

obj-y += rv11xx.o
ifndef CONFIG_SPL_BUILD
obj-$(CONFIG_OPENIPC) += keep.o
endif
ifdef CONFIG_SPL_BUILD
obj-$(CONFIG_MTD_SPI_NAND) += spl_spi_nand.o
endif

# SPDX-License-Identifier: GPL-2.0+
#
# One directory per SoC, named by CONFIG_SYS_SOC.

obj-y += $(patsubst "%",%,$(CONFIG_SYS_SOC))/
obj-$(CONFIG_OPENIPC) += keep.o

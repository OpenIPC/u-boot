# SPDX-License-Identifier: GPL-2.0+
obj-y += stmmac.o mdio.o ctrl.o
ifdef CONFIG_TARGET_HI3535
obj-y += sys_hi3535.o
else ifdef CONFIG_TARGET_HI3521V100_FAMILY
obj-y += sys_godarm.o
else
obj-y += sys_hi3536.o
endif

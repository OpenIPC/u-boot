# SPDX-License-Identifier: GPL-2.0+

# NA51068 (its own map and timer) has na51068.c; every other die soc.c
ifdef CONFIG_NVT_NA51068
obj-y += na51068.o
else
obj-y += soc.o
endif
obj-y += keep.o

# The Cortex-A9 dies, each with a PL310
ifneq ($(CONFIG_NVT_NA51089)$(CONFIG_NVT_NA51055)$(CONFIG_NVT_NA51068),)
obj-y += cache.o
endif

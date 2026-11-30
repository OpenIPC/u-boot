# SPDX-License-Identifier: GPL-2.0+
#
# HiSilicon Hi3536DV100 / Hi3536CV100 boot logo on HDMI and VGA: the
# vendor's VO and HDMI drivers from their U-Boot 2010.06 (product/hiosd),
# trimmed to what a boot logo needs.

obj-y += hi_disp.o hi_logo.o
obj-$(CONFIG_TARGET_HI3536DV100) += hi3536dv100/
obj-$(CONFIG_TARGET_HI3536CV100) += hi3536c/
obj-y += hdmi/
obj-$(CONFIG_HI_JPEGD) += jpegd/

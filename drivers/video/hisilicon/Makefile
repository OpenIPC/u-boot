# SPDX-License-Identifier: GPL-2.0+
#
# HiSilicon NVR boot logo on HDMI and VGA (Hi3536DV100, Hi3536CV100,
# Hi3521DV100/Hi3520DV400, Hi3520DV100/DV200, Hi3515AV100): the vendor's VO and HDMI drivers from
# their U-Boot 2010.06 (product/hiosd), trimmed to what a boot logo needs;
# the Hi3520D's HDMI start is OpenIPC's own (hi3520d_hdmi.c).

obj-y += hi_disp.o hi_logo.o
obj-$(CONFIG_TARGET_HI3536DV100) += hi3536dv100/
obj-$(CONFIG_TARGET_HI3536CV100) += hi3536c/
# the vendor's vo/hi3521d and vo/hi3520dv400 are its vo/hi3536c
obj-$(CONFIG_TARGET_HI3521DV100_FAMILY) += hi3536c/
obj-$(CONFIG_TARGET_HI3520DV100_FAMILY) += hi3520d/
obj-$(CONFIG_HI3520D_HDMI) += hi3520d_hdmi.o
obj-$(CONFIG_TARGET_HI3536DV100) += hdmi/
obj-$(CONFIG_TARGET_HI3536CV100) += hdmi/
obj-$(CONFIG_TARGET_HI3521DV100_FAMILY) += hdmi/
obj-$(CONFIG_HI_JPEGD) += jpegd/

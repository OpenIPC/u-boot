# SPDX-License-Identifier: GPL-2.0+
#
# HiSilicon NVR boot logo on HDMI and VGA (Hi3536DV100, Hi3536CV100,
# Hi3521DV100/Hi3520DV400, Hi3520DV100/DV200, Hi3515AV100, Hi3521V100, Hi3520AV100, Hi3535, Hi3521A/Hi3520DV300, Hi3531A): the vendor's VO and HDMI drivers from
# their U-Boot 2010.06 (product/hiosd), trimmed to what a boot logo needs;
# the HDMI start of the Hi3520D, godarm, Hi3535, Hi3521A and Hi3531A dies is
# OpenIPC's own
# (hi3520d_hdmi.c).

obj-y += hi_disp.o hi_logo.o
obj-$(CONFIG_TARGET_HI3536DV100) += hi3536dv100/
obj-$(CONFIG_TARGET_HI3536CV100) += hi3536c/
# the vendor's vo/hi3521d and vo/hi3520dv400 are its vo/hi3536c
obj-$(CONFIG_TARGET_HI3521DV100_FAMILY) += hi3536c/
obj-$(CONFIG_TARGET_HI3536V100) += hi3536v100/
ifdef CONFIG_TARGET_HI3521V100_FAMILY
obj-y += godarm/
else
obj-$(CONFIG_TARGET_HI3520DV100_FAMILY) += hi3520d/
endif
obj-$(CONFIG_TARGET_HI3535) += hi3535/
obj-$(CONFIG_TARGET_HI3521A_FAMILY) += hi3521a/
obj-$(CONFIG_TARGET_HI3531A) += hi3531a/
obj-$(CONFIG_HI3520D_HDMI) += hi3520d_hdmi.o
obj-$(CONFIG_TARGET_HI3536DV100) += hdmi/
obj-$(CONFIG_TARGET_HI3536CV100) += hdmi/
obj-$(CONFIG_TARGET_HI3521DV100_FAMILY) += hdmi/
# the Hi3536 V100's own TX, a Silicon Image core (not hdmi_v2)
obj-$(CONFIG_TARGET_HI3536V100) += hdmi_hi3536v100/
obj-$(CONFIG_HI_JPEGD) += jpegd/

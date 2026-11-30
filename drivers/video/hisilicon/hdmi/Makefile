# SPDX-License-Identifier: GPL-2.0+
#
# The vendor's HDMI 2.0 TX driver (hdmi_v2) as its U-Boot 2010.06 built it
# for a boot picture: video path, AVI/vendor InfoFrames, SCDC off, PHY.
# No HDCP, CEC, MHL, EDID or audio.

hdmi-product-$(CONFIG_TARGET_HI3536DV100) := hi3536dv100
hdmi-product-$(CONFIG_TARGET_HI3536CV100) := hi3536c
# the vendor's product/hi3521d (also Hi3520DV400's) is its hi3536c but for
# the PHY reset, which hdmi_product_define.c keys to the chip
hdmi-product-$(CONFIG_TARGET_HI3521DV100_FAMILY) := hi3536c
HDMI_PRODUCT := $(hdmi-product-y)

ccflags-$(CONFIG_TARGET_HI3536DV100) += -DCHIP_TYPE_hi3536dv100
ccflags-$(CONFIG_TARGET_HI3536CV100) += -DCHIP_TYPE_hi3536cv100
ccflags-$(CONFIG_TARGET_HI3521DV100_FAMILY) += -DCHIP_TYPE_hi3521dv100
ccflags-y += -DHDMI_BUILD_IN_BOOT -DCONFIG_HDMI_BVT_SDK -DDVI_SUPPORT \
	-DHDMI_SUPPORT_LOGIC_HISIV100 -DHDMI_SCDC_SUPPORT
ccflags-y += -I$(srctree)/$(src) -I$(srctree)/$(src)/drv \
	-I$(srctree)/$(src)/drv/hal -I$(srctree)/$(src)/drv/hal/emi \
	-I$(srctree)/$(src)/drv/hal/ctrl/hisiv100 \
	-I$(srctree)/$(src)/drv/hal/ctrl/hisiv100/regs \
	-I$(srctree)/$(src)/drv/hal/phy/hisiv100 \
	-I$(srctree)/$(src)/drv/hal/phy/hisiv100/regs \
	-I$(srctree)/$(src)/drv/product/$(HDMI_PRODUCT) \
	-I$(srctree)/$(src)/drv/product/$(HDMI_PRODUCT)/regs

obj-y += boot_hdmi_intf.o
obj-y += drv/drv_hdmi_common.o drv/drv_hdmi_infoframe.o
obj-y += drv/hal/ctrl/hisiv100/hdmi_hal_intf.o \
	drv/hal/ctrl/hisiv100/hdmi_hal_ddc.o \
	drv/hal/ctrl/hisiv100/hdmi_hal_ncts.o \
	drv/hal/ctrl/hisiv100/hdmi_hal_ctrl.o \
	drv/hal/ctrl/hisiv100/hdmi_hal_scdc.o
obj-y += drv/hal/ctrl/hisiv100/regs/hdmi_reg_aon.o \
	drv/hal/ctrl/hisiv100/regs/hdmi_reg_ctrl.o \
	drv/hal/ctrl/hisiv100/regs/hdmi_reg_tx.o \
	drv/hal/ctrl/hisiv100/regs/hdmi_reg_video_path.o
obj-y += drv/hal/phy/hisiv100/hdmi_hal_phy.o \
	drv/hal/phy/hisiv100/regs/hdmi_reg_dphy.o
obj-y += drv/product/$(HDMI_PRODUCT)/hdmi_product_define.o \
	drv/product/$(HDMI_PRODUCT)/regs/hdmi_reg_crg.o

# SPDX-License-Identifier: GPL-2.0+
#
# The Hi3536 V100's HDMI transmitter (a Silicon Image core) as the vendor's
# U-Boot 2010.06 built it for a boot picture (product/hiosd/hdmi/hi3536,
# drv/Makefile, HDMI_BUILD_IN_BOOT): video path, AVI/vendor InfoFrames,
# TMDS on and off. No HDCP, CEC, MHL, EDID or audio.

H := drv/hal/hi3536
ccflags-y += -DHDMI_BUILD_IN_BOOT -DCONFIG_HDMI_BVT_SDK
ccflags-y += -I$(srctree)/$(src) -I$(srctree)/$(src)/drv \
	-I$(srctree)/$(src)/drv/hal -I$(srctree)/$(src)/$(H) \
	-I$(srctree)/$(src)/$(H)/driver \
	-I$(srctree)/$(src)/$(H)/driver/common \
	-I$(srctree)/$(src)/$(H)/driver/cra \
	-I$(srctree)/$(src)/$(H)/driver/tx \
	-I$(srctree)/$(src)/$(H)/driver/tx/tx_hdmi \
	-I$(srctree)/$(src)/$(H)/driver/tx/videopath \
	-I$(srctree)/$(src)/$(H)/library/log \
	-I$(srctree)/$(src)/$(H)/library/malloc \
	-I$(srctree)/$(src)/$(H)/library/obj \
	-I$(srctree)/$(src)/$(H)/library/time \
	-I$(srctree)/$(src)/$(H)/platform

obj-y += boot_hdmi_intf.o drv/drv_hdmi_infoframe.o $(H)/hdmi_hal.o
obj-y += $(H)/driver/common/si_drv_common.o \
	$(H)/driver/tx/si_drv_tx.o \
	$(H)/driver/tx/tx_hdmi/si_mod_tx_hdmi.o \
	$(H)/driver/tx/videopath/si_mod_videopath.o \
	$(H)/driver/tx/videopath/si_mod_videopath_cra.o \
	$(H)/driver/cra/si_drv_cra.o
obj-y += $(H)/library/log/si_lib_log.o \
	$(H)/library/malloc/si_lib_malloc.o \
	$(H)/library/obj/si_lib_obj.o \
	$(H)/library/time/si_lib_time.o \
	$(H)/platform/platform.o $(H)/platform/sii_time.o

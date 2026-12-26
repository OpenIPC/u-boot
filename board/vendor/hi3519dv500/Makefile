#
# (C) Copyright 2000-2004
# Wolfgang Denk, DENX Software Engineering, wd@denx.de.
#
# SPDX-License-Identifier:	GPL-2.0+
#

obj-$(CONFIG_TARGET_HI3519DV500_FAMILY)	:= hi3519dv500.o

# bootm starts Linux through the secure loader and BL31 (bl31_handoff.c,
# bl31.README).
obj-$(CONFIG_TARGET_HI3519DV500_FAMILY)	+= bl31_handoff.o bl31_blob.o
AFLAGS_bl31_blob.o := -I$(srctree)/$(src)
$(obj)/bl31_blob.o: $(src)/bl31.bin

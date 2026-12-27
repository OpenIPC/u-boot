# SPDX-License-Identifier: GPL-2.0+
#
# Ingenic A1: ddr_params_creator is built and run once per package

obj-y += params.o
obj-$(CONFIG_SPL_BUILD) += ddr/

a1-chips := a1n a1x a1l a1a a1nt
a1-creator-src := $(srctree)/$(src)/ddr/ddr_params_creator.c \
	$(srctree)/$(src)/ddr/ddr3_params.c

# The target's headers after the host's, so <stdio.h> is the host's
a1-creator-flags := -idirafter $(srctree)/include -idirafter $(objtree)/include \
	-idirafter $(srctree)/arch/mips/include \
	-idirafter $(srctree)/arch/mips/mach-ingenic/include \
	-idirafter $(srctree)/arch/mips/mach-ingenic/a1/include \
	-idirafter $(srctree)/arch/mips/mach-ingenic/xburst2/include \
	-DUSE_HOSTCC -w

quiet_cmd_a1_creator = HOSTCC  $@
      cmd_a1_creator = $(HOSTCC) $(KBUILD_HOSTCFLAGS) $(a1-creator-flags) \
	-DCONFIG_$(shell echo $* | tr a-z A-Z) -o $@ $(a1-creator-src)

$(obj)/%_params_creator: $(a1-creator-src) \
		$(srctree)/arch/mips/mach-ingenic/include/mach/a1-hw.h FORCE
	$(call if_changed,a1_creator)

quiet_cmd_a1_values = GEN     $@
      cmd_a1_values = $< $(shell echo $* | tr a-z A-Z) > $@

$(obj)/%_ddr.h: $(obj)/%_params_creator FORCE
	$(call if_changed,a1_values)

targets += $(a1-chips:%=%_params_creator) $(a1-chips:%=%_ddr.h)
.SECONDARY: $(a1-chips:%=$(obj)/%_params_creator)
ccflags-y += -I$(obj)
$(obj)/params.o: $(a1-chips:%=$(obj)/%_ddr.h)

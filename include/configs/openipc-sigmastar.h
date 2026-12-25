/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * SigmaStar's parameters for the OpenIPC layer.
 *
 * The layer itself is not on this branch: common/openipc.c,
 * include/openipc.h, include/configs/openipc-common.h and
 * openipc/common.config are the one copy every SoC family shares, in
 * shared/ on the openipc branch, and build.sh lays them over this tree.
 * The default environment, the bootargs and the boot command are there;
 * here is only what differs on SigmaStar. openipc-common.h lists the
 * parameters and their defaults.
 */

#ifndef __OPENIPC_SIGMASTAR_H
#define __OPENIPC_SIGMASTAR_H

#define OPENIPC_VENDOR		"sigmastar"

/*
 * Where the vendor U-Boot reads the kernel: 16 MiB above its load address,
 * 0x20008000
 */
#define OPENIPC_BASEADDR	0x21000000

/*
 * What the kernel is told about memory. infinity3: mem=, all of the DRAM,
 * as the vendor U-Boot passes; the media drivers take their buffers from
 * the kernel. The later dies: LX_MEM and the MMA heap, as OpenIPC's vendor
 * U-Boot passes them; ss_set_mem_env() sets memlx and memsz at every boot,
 * and bcargs: where the boot counter and ramoops are, in the block of DDR
 * kept for them (ss_keep_base()).
 */
#ifdef CONFIG_SS_MMA_BOOTARGS
#define OPENIPC_MEMARGS_HEAD ""
#if defined(CONFIG_SS_INFINITY2M) || defined(CONFIG_SS_IFADO)
/*
 * The i2m SDK's kernels also take the MMA heap out of memblock
 * (KERNEL_BOOT_ENV in project/configs/nvr/i2m): without it mi_sys dies at
 * load (BUG in MI_SYSCFG_CmdqAllocateBuffer).
 */
#define OPENIPC_MEMARGS_TAIL " LX_MEM=\\${memlx} mma_heap=mma_heap_name0,miu=0,sz=\\${memsz} cma=2M mma_memblock_remove=1 \\${bcargs}"
#else
#define OPENIPC_MEMARGS_TAIL " LX_MEM=\\${memlx} mma_heap=mma_heap_name0,miu=0,sz=\\${memsz} cma=2M \\${bcargs}"
#endif
#elif PHYS_SDRAM_1_SIZE == 0x08000000
#define OPENIPC_OSMEM		"128M"
#else
#define OPENIPC_OSMEM		"64M"
#endif

/*
 * No boot limit where no DDR is kept for the boot counter (SS_KEEP_BLOCK):
 * the count there is lost at a reset or cannot be cleared by the firmware.
 */
#ifndef CONFIG_SS_KEEP_BLOCK
#define OPENIPC_BOOTLIMIT	0
#endif

/*
 * The flash's MTD name in the vendor kernels. NOR: drivers/mstar/flash_isp's
 * (the vendor U-Boot passes mtdparts=NOR_FLASH:...); the SGS kernels, which
 * carry Iford, Ifliegen and Ifado (drivers/sgs_common/flash/nor), call it
 * nor0. NAND: mtdparts=nand0:...
 */
#if defined(CONFIG_SS_IFORD_FAMILY) || defined(CONFIG_SS_IFADO)
#define OPENIPC_SFC_NOR		"nor0"
#else
#define OPENIPC_SFC_NOR		"NOR_FLASH"
#endif
#define OPENIPC_SFC_NAND	"nand0"

/* A plain make has no shared layer: say how to get it. GCC before 5 has
 * no __has_include and goes straight to the include. */
#ifdef __has_include
#if !__has_include("openipc-common.h")
#error "openipc-common.h is missing: build with build.sh, which brings the shared OpenIPC layer"
#endif
#endif
#include "openipc-common.h"

#endif /* __OPENIPC_SIGMASTAR_H */

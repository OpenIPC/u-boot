/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * The memory map of the Novatek die U-Boot is built for: the drivers and
 * the board code include this rather than a die's own header.
 */

#ifndef __NVT_HARDWARE_H
#define __NVT_HARDWARE_H

#if defined(CONFIG_NVT_NA511XX)
#include <asm/arch/na511xx.h>
#elif defined(CONFIG_NVT_NA51068)
#include <asm/arch/na51068.h>
#else
#include <asm/arch/na51089.h>
#endif

#ifndef __ASSEMBLY__
/* The device tree the loader left (SHMINFO), or NULL */
const void *nvt_loader_fdt(void);

/* The last 36 KiB of the DDR: ramoops, then the boot counter (keep.c) */
#define NVT_KEEP_SIZE		0x9000
#define NVT_KEEP_RAMOOPS_SIZE	0x8000
phys_addr_t nvt_keep_base(void);
int nvt_keep_fdt(void *blob);
struct lmb;
/* reserve(lo..hi) but where ${fdtaddr}'s tree has the two nodes */
void nvt_keep_lmb_reserve(struct lmb *lmb, phys_addr_t lo, phys_addr_t hi,
			  void (*reserve)(struct lmb *, phys_addr_t, phys_addr_t));
/* What Linux gets of the DDR (mem=), the board's */
ulong nvt_osmem(void);
/* Where the media pool after ${osmem} ends: at the kept block, past Linux */
static inline ulong nvt_media_end(ulong osmem)
{
	ulong end = nvt_keep_base() - NVT_DDR_BASE;

	return osmem <= end ? end : osmem;
}
#endif

#endif

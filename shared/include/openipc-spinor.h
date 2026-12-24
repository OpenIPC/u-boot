/* SPDX-License-Identifier: GPL-2.0+ */
/* SPI NOR status register layout by JEDEC ID, for the unlock at probe */
#ifndef __OPENIPC_SPINOR_H
#define __OPENIPC_SPINOR_H

#include <linux/types.h>

/* Bytes by the JEDEC capacity code, the ID's third byte; 0: not a size */
static inline u32 openipc_spinor_size(u8 cap)
{
	if (cap >= 0x10 && cap <= 0x1c)
		return 1U << cap;
	if (cap >= 0x20 && cap <= 0x22)
		return 1U << (cap - 6);
	return 0;
}

static inline int openipc_spinor_xmc_sr2(u8 mfr, u8 dev)
{
	return mfr == 0x20 &&
	       (dev == 0x40 || dev == 0x41 || dev == 0x50);
}

static inline int openipc_spinor_sr2(u8 mfr, u8 dev)
{
	switch (mfr) {
	case 0x20:
		return openipc_spinor_xmc_sr2(mfr, dev);
	case 0xef:
	case 0xc8:
	case 0x5e:
	case 0x68:
	case 0x85:
	case 0x0b:
	case 0xa1:
	case 0xe0:
	case 0xba:
	case 0x54:
	case 0xd8:
	case 0xf8:
	case 0xe5:
		return 1;
	}
	return 0;
}

static inline int openipc_spinor_wps(u8 mfr, u8 dev)
{
	return mfr == 0xef || openipc_spinor_xmc_sr2(mfr, dev);
}

static inline u8 openipc_spinor_sr1_mask(int sr2, u8 mfr, u8 dev, u8 cap)
{
	return sr2 && !(mfr == 0xc8 && dev == 0x40 && cap == 0x19) ?
	       0xfc : 0xbc;
}

#endif

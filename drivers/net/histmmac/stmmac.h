/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * HiSilicon's STMMAC (Synopsys GMAC behind the TNK TOE wrapper) for
 * U-Boot, from the Hi3536 SDK V2.0.2.0 U-Boot 2010.06 drivers/net/stmmac.
 */
#ifndef __STMMAC_H__
#define __STMMAC_H__

#include <common.h>
#include <command.h>
#include <asm/io.h>
#include <malloc.h>
#include <net.h>
#include <miiphy.h>
#include <linux/delay.h>

#define MAC_LEN			6
#define MAX_PHY_NAME_LEN	16

#define DEFAULT_PHY_LINK_TIMES	20000

#define STMMAC_LINKED		(1 << 0)

#define GMAC0_PORT		0
#ifndef STMMAC_SINGLE_MAC
#define GMAC1_PORT		1
#endif

#define STMMAC_IOBASE		STMMAC_GMACADDR
#define STMMAC_IOBASE_DMA	STMMAC_DMAADDR

/* Enhanced descriptors: one for TX, a ring of two for RX */
struct dma_desc_tx {
	u32 volatile status;
	u32 volatile length;
	u32 volatile buffer1;
	u32 volatile buffer2;
};

struct dma_desc_rx {
	u32 volatile status_0;
	u32 volatile length_0;
	u32 volatile buffer1_0;
	u32 volatile buffer2_0;
	u32 volatile status_1;
	u32 volatile length_1;
	u32 volatile buffer1_1;
	u32 volatile buffer2_1;
};

struct stmmac_netdev_local {
	unsigned long iobase_gmac;	/* MAC registers */
	unsigned long iobase_dma;	/* DMA registers */
	int port;			/* 0: GMAC0, 1: GMAC1 */
	char *phy_name;
	int link_stat;
};

#endif

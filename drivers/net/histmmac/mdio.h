/* SPDX-License-Identifier: GPL-2.0+ */
#ifndef __STMMAC_MDIO_H__
#define __STMMAC_MDIO_H__

#include "stmmac.h"

extern unsigned char GMAC0_PHY_ADDR;
#ifndef STMMAC_SINGLE_MAC
extern unsigned char GMAC1_PHY_ADDR;
#endif
extern char GMAC0_PHY_NAME[MAX_PHY_NAME_LEN];
#ifndef STMMAC_SINGLE_MAC
extern char GMAC1_PHY_NAME[MAX_PHY_NAME_LEN];
#endif

struct stmmac_mdio_local {
	unsigned long iobase_phys;
	unsigned long csr_clk;
};

unsigned int get_phy_device(char *devname, unsigned char phyaddr);
int stmmac_mdiobus_driver_init(void);

#endif

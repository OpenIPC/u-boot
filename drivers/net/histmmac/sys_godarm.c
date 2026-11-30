// SPDX-License-Identifier: GPL-2.0+
/*
 * The TNK TOE's clock and MAC interface on the Hi3521V100/Hi3520AV100,
 * from the Hi3521 SDK V1.0.8.1 U-Boot 2010.06 drivers/net/stmmac/
 * sys_godarm.c.
 */
#include "stmmac.h"
#include "sys_godarm.h"

/* the TOE runs at 100 MHz, or at half the bus clock */
unsigned long get_tnkclk(unsigned long busclk)
{
	if (readl(SYS_CTRL_BASE + TOE_CLK_SRST) & TOE_CLK_DEF_100M)
		return TOE_DEFAULT_CLK;
	return busclk >> 1;
}

/* the negotiated link into TOE_MAC_INTERFACE, the MAC interface in reset */
void reset_mac_interface_single(int val)
{
	unsigned int reg;

	reg = readl(SYS_CTRL_BASE + TOE_CLK_SRST);
	reg |= TOE_MAC_IF_SRST;
	writel(reg, SYS_CTRL_BASE + TOE_CLK_SRST);

	writel(val, SYS_CTRL_BASE + TOE_MAC_INTERFACE);
	readl(SYS_CTRL_BASE + TOE_MAC_INTERFACE);

	reg &= ~TOE_MAC_IF_SRST;
	writel(reg, SYS_CTRL_BASE + TOE_CLK_SRST);
}

/* the vendor U-Boot does not reset the PHY on this die */
void stmmac_external_phy_reset(int port_id)
{
}

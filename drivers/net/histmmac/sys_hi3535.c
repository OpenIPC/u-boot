// SPDX-License-Identifier: GPL-2.0+
/*
 * The TNK TOE's clock and MAC interface on the Hi3535, from the Hi3535 SDK
 * V2.0.3.0 U-Boot 2010.06 drivers/net/stmmac/sys_hi3535.c.
 */
#include "stmmac.h"
#include "sys_hi3535.h"

/* the TOE runs at 100 MHz or 150 MHz, as TOE_RST bit 11 says */
unsigned long get_tnkclk(unsigned long busclk)
{
	if (readl(SYS_CTRL_BASE + TOE_RST) & TOE_CLK_DEF_100M)
		return TOE_DEFAULT_CLK_100M;
	return TOE_DEFAULT_CLK_150M;
}

/* the negotiated link into TOE_MAC_INTERFACE, MAC 0's interface in reset */
void reset_mac_interface_single(int val)
{
	unsigned int reg;

	reg = readl(SYS_CTRL_BASE + TOE_RST);
	reg |= 0x10;
	writel(reg, SYS_CTRL_BASE + TOE_RST);

	writel(val, SYS_CTRL_BASE + TOE_MAC_INTERFACE);
	readl(SYS_CTRL_BASE + TOE_MAC_INTERFACE);

	reg &= ~0x10;
	writel(reg, SYS_CTRL_BASE + TOE_RST);
}

/* the same with both MACs' interfaces in reset */
void reset_mac_interface_dual(int val)
{
	unsigned int reg;

	reg = readl(SYS_CTRL_BASE + TOE_RST);
	reg |= 0x50;
	writel(reg, SYS_CTRL_BASE + TOE_RST);

	writel(val, SYS_CTRL_BASE + TOE_MAC_INTERFACE);
	readl(SYS_CTRL_BASE + TOE_MAC_INTERFACE);

	reg &= ~0x50;
	writel(reg, SYS_CTRL_BASE + TOE_RST);
}

/*
 * The vendor's Hi3535 U-Boot never pulses a PHY reset: its stmmac driver,
 * board code and config have none (its register table only drives GPIO0_4
 * high, 0x20150400 / 0x20150040). So there is nothing to do here, and
 * nothing here holds a PHY in reset.
 */
void stmmac_external_phy_reset(int port_id)
{
}

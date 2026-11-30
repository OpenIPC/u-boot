/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * The TNK TOE's clock and MAC interface registers in the CRG of the
 * Hi3535, from the Hi3535 SDK V2.0.3.0 U-Boot 2010.06
 * drivers/net/stmmac/sys_hi3535.h.
 */
#ifndef __STMMAC_SYS_HI3535_H
#define __STMMAC_SYS_HI3535_H

#define SYS_CTRL_BASE           0x20030000	/* the CRG */

#define TOE_MAC_INTERFACE       0x000000ec
#define TOE_RST                 0x000000c8

#define TOE_CLK_DEF_100M	0x00000800
#define TOE_DEFAULT_CLK_100M	100000000
#define TOE_DEFAULT_CLK_150M	150000000

unsigned long get_tnkclk(unsigned long busclk);
void reset_mac_interface_single(int val);
void reset_mac_interface_dual(int val);
void stmmac_external_phy_reset(int port_id);

#endif

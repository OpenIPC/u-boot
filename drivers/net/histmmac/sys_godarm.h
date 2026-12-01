/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * The TNK TOE's clock and MAC interface registers in the CRG of the
 * Hi3521V100/Hi3520AV100 ("godarm"), from the Hi3521 SDK V1.0.8.1 U-Boot
 * 2010.06 drivers/net/stmmac/sys_godarm.h.
 */
#ifndef __STMMAC_SYS_GODARM_H
#define __STMMAC_SYS_GODARM_H
#define SYS_CTRL_BASE           0x20030000

#define TOE_CLK_SRST            0x000000cc
#define TOE_MAC_INTERFACE       0x000000ec
#define TOE_RST                 0x000000c8

#define TOE_CLK_DEF_100M        0x00000010
#define TOE_MAC_IF_SRST         0x00000020
/* the vendor's 0x00100000 here is a typo for 100 MHz: its MDIO clock
 * range table then matched nothing */
#define TOE_DEFAULT_CLK         100000000

unsigned long get_tnkclk(unsigned long busclk);
void reset_mac_interface_single(int val);
void stmmac_external_phy_reset(int port_id);

#endif

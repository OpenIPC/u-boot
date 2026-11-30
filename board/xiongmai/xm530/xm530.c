// SPDX-License-Identifier: GPL-2.0+
/*
 * Xiongmai XM530 / XM550 camera board, from the vendor U-Boot 2014.04
 * (board/xm/xm530/xm530.c). PLL and DDR set-up live in arch/arm/mach-xm.
 */

#include <common.h>
#include <init.h>
#include <net.h>
#include <netdev.h>
#include <openipc.h>
#include <phy.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <asm/arch/xm.h>
#include <linux/delay.h>

DECLARE_GLOBAL_DATA_PTR;

int board_init(void)
{
	gd->bd->bi_boot_params = XM_DDR_BASE + 0x100;
	return 0;
}

int misc_init_r(void)
{
	return openipc_helper();
}

#ifdef CONFIG_ETH_DESIGNWARE
#ifdef CONFIG_XM_V200
#ifndef CONFIG_TARGET_XM535
/* The MAC's MDIO registers: GMII address (PA 15:11, GR 10:6, GW, GB) and data */
#define GMAC_GMII_ADDR	(XM_GMAC_BASE + 0x10)
#define GMAC_GMII_DATA	(XM_GMAC_BASE + 0x14)
/* The PHY's MDIO address on these boards */
#define V200_PHY_ADDR	1

static int v200_mdio_wait(void)
{
	int i;

	for (i = 0; i < 10000; i++) {
		if (!(readl(GMAC_GMII_ADDR) & 1))
			return 0;
		udelay(1);
	}
	return -1;
}

static int v200_mdio_read(int reg)
{
	if (v200_mdio_wait())
		return -1;
	writel(V200_PHY_ADDR << 11 | reg << 6 | 1, GMAC_GMII_ADDR);
	if (v200_mdio_wait())
		return -1;
	return readl(GMAC_GMII_DATA) & 0xffff;
}

static int v200_mdio_write(int reg, u16 val)
{
	if (v200_mdio_wait())
		return -1;
	writel(val, GMAC_GMII_DATA);
	writel(V200_PHY_ADDR << 11 | reg << 6 | 3, GMAC_GMII_ADDR);
	return v200_mdio_wait();
}

/*
 * Per-PHY set-up after the reset, as the XM530V200 and XM232 vendor U-Boots
 * do it: they read the PHY's ID at MDIO address 1 and
 * - for the RTL8201F (001c:c816) set the RMII pad mode to 0x130, not 0x20;
 * - for the Motorcomm YT8512 (0000:0128) write 0x67 to its extended
 *   register 0x50 (address in register 0x1e, data in 0x1f), which turns on
 *   its RMII reference clock output (bit 6).
 * Any other PHY is left as it is. The low 4 bits of the second ID word
 * are the silicon revision: any revision of either model gets its set-up.
 */
static void v200_phy_fixup(void)
{
	int id1, id2;

	/* the MAC configuration the vendor sets before it talks MDIO */
	writel(0xc88c, XM_GMAC_BASE);
	mdelay(1);

	id1 = v200_mdio_read(MII_PHYSID1);
	id2 = v200_mdio_read(MII_PHYSID2);
	printf("PHY id %04x:%04x\n", id1 & 0xffff, id2 & 0xffff);

	if (id1 < 0 || id2 < 0)
		return;
	if (id1 == 0x0000 && (id2 & 0xfff0) == 0x0120) {
		if (v200_mdio_write(0x1e, 0x50) || v200_mdio_write(0x1f, 0x67))
			printf("PHY: MDIO timeout, its RMII clock may be off\n");
	} else if (id1 == 0x001c && (id2 & 0xfff0) == 0xc810) {
		writel(0x130, XM_GPIO_BASE + 0xC48);
	}
}
#endif

/*
 * The V200 series has an external RMII PHY: its pads, then its reset
 * on pad 0x224 (output low, then high), as the vendor U-Boots set them.
 */
int board_eth_init(struct bd_info *bis)
{
#ifdef CONFIG_TARGET_XM535
	static const u32 pads[] = { 0x82, 0x32, 0x32, 0x72, 0x42, 0x42, 0x42, 0x42, 0x32 };
	const u32 rmii = 0x18;
#else
	static const u32 pads[] = { 0x82, 0x82, 0x82, 0x82, 0x82, 0x82, 0x82, 0x82, 0x82 };
	const u32 rmii = 0x20;
#endif
	int i;

	for (i = 0; i < ARRAY_SIZE(pads); i++)
		writel(pads[i], XM_GPIO_BASE + 0x200 + i * 4);
	writel(rmii, XM_GPIO_BASE + 0xC48);
	writel(0x400, XM_GPIO_BASE + 0x224);
	mdelay(100);
	writel(0xC00, XM_GPIO_BASE + 0x224);
	mdelay(100);
#ifndef CONFIG_TARGET_XM535
	v200_phy_fixup();
#endif

	return designware_initialize(XM_GMAC_BASE, PHY_INTERFACE_MODE_RMII);
}
#else
int board_eth_init(struct bd_info *bis)
{
	/* MAC glue: RMII, clocks, then the internal PHY out of reset */
	writel(0, XM_GMAC_GLUE + 0x00);
	writel(1, XM_GMAC_GLUE + 0x04);
	writel(1, XM_GMAC_GLUE + 0x08);
	writel(0, XM_GMAC_GLUE + 0x10);
	writel(0, XM_GMAC_GLUE + 0x14);
	writel(1, XM_GMAC_GLUE + 0x18);
	writel(7, XM_GMAC_GLUE + 0x1C);
	writel(1, XM_GMAC_GLUE + 0x20);
	writel(1, XM_GMAC_GLUE + 0x38);
	writel(1, XM_GMAC_GLUE + 0x3C);
	writel(1, XM_GMAC_GLUE + 0x40);
	writel(1, XM_GMAC_GLUE + 0x50);
	writel(0, XM_GMAC_GLUE + 0x0C);
	udelay(100);
	writel(1, XM_GMAC_GLUE + 0x0C);
	udelay(100);
	writel(0x80, XM_GPIO_BASE + 0x404);

	return designware_initialize(XM_GMAC_BASE, PHY_INTERFACE_MODE_RMII);
}
#endif
#endif

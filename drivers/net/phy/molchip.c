// SPDX-License-Identifier: GPL-2.0+
/*
 * The 10/100 PHY inside Molchip's FY01
 *
 * Written from the MC6630 SDK's U-Boot, drivers/net/phy/molchip_net_phy.c.
 * The analogue settings are that driver's; nothing public documents them.
 */

#include <common.h>
#include <phy.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include <asm/arch/fy01.h>

#define MOL_PAGE		0x1f
#define MOL_CTL			0x13		/* page 0 */
#define  MOL_CTL_LED_MODE	BIT(2)
#define  MOL_CTL_RMII		BIT(5)
#define  MOL_CTL_FIFO32		BIT(9)
#define  MOL_CTL_LED_MODE1	BIT(11)
#define MOL_PCS_STATUS		0x14		/* page 4 */
#define  MOL_PCS_LOCKED		BIT(15)

static const struct {
	u8 reg;
	u16 val;
} mol_settings[] = {
	{ MOL_PAGE, 0 },
	{ 0x14, 0x2000 },			/* Auto-MDIX */
	{ MOL_PAGE, 2 },
	{ 0x11, 0x8059 }, { 0x12, 0x8975 }, { 0x13, 0xba60 },
	{ MOL_PAGE, 4 },
	{ 0x12, 0x5a40 },
	{ MOL_PAGE, 1 },
	{ 0x10, 0x7560 }, { 0x11, 0xa528 }, { 0x13, 0xa448 },
	{ 0x14, 0x3780 }, { 0x15, 0xb600 }, { 0x16, 0xc800 },
	{ MOL_PAGE, 2 },
	/* A table of 31, its index in the high bits */
	{ 0x16, 0x6f00 }, { 0x16, 0x6f8c }, { 0x16, 0x7018 }, { 0x16, 0x70a2 },
	{ 0x16, 0x712a }, { 0x16, 0x71aa }, { 0x16, 0x722a }, { 0x16, 0x72a2 },
	{ 0x16, 0x7318 }, { 0x16, 0x738c }, { 0x16, 0x7400 }, { 0x16, 0x748c },
	{ 0x16, 0x7518 }, { 0x16, 0x75a2 }, { 0x16, 0x762a }, { 0x16, 0x76a2 },
	{ 0x16, 0x7722 }, { 0x16, 0x77a2 }, { 0x16, 0x7822 }, { 0x16, 0x78a2 },
	{ 0x16, 0x7922 }, { 0x16, 0x79a2 }, { 0x16, 0x7a22 }, { 0x16, 0x7aa2 },
	{ 0x16, 0x7b22 }, { 0x16, 0x7b94 }, { 0x16, 0x7c08 }, { 0x16, 0x7c84 },
	{ 0x16, 0x7d00 }, { 0x16, 0x7d80 }, { 0x16, 0x5d80 },
	{ MOL_PAGE, 0 },
};

static int mol_write(struct phy_device *phydev, int reg, u16 val)
{
	return phy_write(phydev, MDIO_DEVAD_NONE, reg, val);
}

static int mol_read(struct phy_device *phydev, int reg)
{
	return phy_read(phydev, MDIO_DEVAD_NONE, reg);
}

static int mol_reset(struct phy_device *phydev)
{
	int i, val = BMCR_RESET;

	mol_write(phydev, MOL_PAGE, 0);
	mol_write(phydev, MII_BMCR, BMCR_RESET | BMCR_ANENABLE);
	for (i = 0; i < 500 && val >= 0 && (val & BMCR_RESET); i++) {
		mdelay(1);
		val = mol_read(phydev, MII_BMCR);
	}
	if (val < 0 || (val & BMCR_RESET)) {
		printf("FY01 PHY: stuck in reset\n");
		return -ETIMEDOUT;
	}
	mdelay(100);
	return 0;
}

static int mol_config(struct phy_device *phydev)
{
	int i, val, ret;

	mol_write(phydev, MOL_PAGE, 0);
	val = mol_read(phydev, MOL_CTL);
	if (val < 0)
		return val;
	if (phydev->interface == PHY_INTERFACE_MODE_RMII)
		val |= MOL_CTL_RMII | MOL_CTL_FIFO32;
	else
		val &= ~MOL_CTL_RMII;
	val |= MOL_CTL_LED_MODE1;
	val &= ~MOL_CTL_LED_MODE;
	mol_write(phydev, MOL_CTL, val);

	for (i = 0; i < ARRAY_SIZE(mol_settings); i++)
		mol_write(phydev, mol_settings[i].reg, mol_settings[i].val);

	ret = mol_reset(phydev);
	return ret ? ret : genphy_config(phydev);
}

/*
 * At 100 Mbit/s the descrambler may fail to lock although the link is up;
 * the vendor's driver resets the PHY and its clock until it does.
 */
static int mol_startup(struct phy_device *phydev)
{
	int i, val, ret;

	for (i = 0; i <= 10; i++) {
		ret = genphy_update_link(phydev);
		if (ret)
			return ret;
		ret = genphy_parse_link(phydev);
		if (ret || !phydev->link || phydev->speed != SPEED_100)
			return ret;

		mol_write(phydev, MOL_PAGE, 4);
		mol_read(phydev, MOL_PCS_STATUS);	/* latched */
		val = mol_read(phydev, MOL_PCS_STATUS);
		mol_write(phydev, MOL_PAGE, 0);
		if (val >= 0 && (val & MOL_PCS_LOCKED))
			return 0;

		/* This takes the settings with it, and the link */
		fy_ephy_clk_reset();
		ret = mol_config(phydev);
		if (ret)
			return ret;
		mdelay(1000);
	}
	printf("FY01 PHY: no lock at 100 Mbit/s\n");
	phydev->link = 0;
	return -ETIMEDOUT;
}

static struct phy_driver mol_driver = {
	.name = "Molchip FY01 PHY",
	.uid = 0x00177c01,
	.mask = 0x001fffff,
	.features = PHY_BASIC_FEATURES,
	.config = mol_config,
	.startup = mol_startup,
	.shutdown = genphy_shutdown,
};

int phy_molchip_init(void)
{
	phy_register(&mol_driver);
	return 0;
}

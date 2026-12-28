// SPDX-License-Identifier: GPL-2.0+
/*
 * The two USB 2.0 PHYs of Molchip's FY01, as hosts, with their
 * controllers' clocks and resets.
 *
 * Written from the MC6630 SDK's U-Boot, drivers/usb/phy/molchip_usb2_phy.c.
 */

#include <common.h>
#include <dm.h>
#include <generic-phy.h>
#include <asm/io.h>
#include <asm/arch/fy01.h>
#include <linux/bitops.h>
#include <linux/delay.h>

/* A later revision of the die, by the word in its ROM */
#define FY01_ECO_CHIP_ID	0x38b55000

static void fy01_usb2_pulse(u32 bit)
{
	setbits_le32(FY_AHB_RST, bit);
	mdelay(1);
	clrbits_le32(FY_AHB_RST, bit);
}

static int fy01_usb2_power_on(struct phy *phy)
{
	uint n = phy->id;
	u32 set;

	clrbits_le32(FY_AHB_USB_BIST(n), BIT(0));

	clrsetbits_le32(FY_ANA_USB_CFG, GENMASK(14, 12), 6 << 12);
	clrsetbits_le32(FY_ANA_USB_PARA(n),
			GENMASK(6, 4) | GENMASK(2, 0) | BIT(10),
			2 << 4 | 1 | BIT(11));
	/* Bit 13: VBUS valid and ID low, a host whatever the pins say */
	clrsetbits_le32(FY_ANA_USB_DIG(n),
			BIT(5) | GENMASK(4, 1) | GENMASK(21, 19) | BIT(14) |
			BIT(6),
			BIT(13) | 7 << 1 | 2 << 19);
	set = 7 << 8;
	if (readl(FY_APB_CHIP_ID) == FY01_ECO_CHIP_ID)
		set |= BIT(18) | 3 << 1;
	clrsetbits_le32(FY_ANA_USB_PHY(n), BIT(14) | GENMASK(2, 1) |
			GENMASK(6, 4), set);

	setbits_le32(FY_AHB_CLK, FY_AHB_CKG_USB(n));
	fy01_usb2_pulse(FY_AHB_RST_USB_UTMI(n));
	fy01_usb2_pulse(FY_AHB_RST_USB_AHB(n));
	fy01_usb2_pulse(FY_AHB_RST_USB(n));
	return 0;
}

static int fy01_usb2_of_xlate(struct phy *phy, struct ofnode_phandle_args *args)
{
	if (args->args_count != 1 || args->args[0] > 1)
		return -EINVAL;
	phy->id = args->args[0];
	return 0;
}

static const struct phy_ops fy01_usb2_ops = {
	.of_xlate = fy01_usb2_of_xlate,
	.power_on = fy01_usb2_power_on,
};

static const struct udevice_id fy01_usb2_ids[] = {
	{ .compatible = "molchip,fy01-usb2-phy" },
	{ }
};

U_BOOT_DRIVER(fy01_usb2_phy) = {
	.name = "fy01_usb2_phy",
	.id = UCLASS_PHY,
	.of_match = fy01_usb2_ids,
	.ops = &fy01_usb2_ops,
};

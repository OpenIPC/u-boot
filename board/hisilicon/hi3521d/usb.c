// SPDX-License-Identifier: GPL-2.0+
/*
 * USB 2.0 host clocks and PHY for the OHCI on Hi3521DV100 and Hi3520DV400:
 * the vendor's hiusb_ohci_enable_clk()/hiusb_ohci_disable_clk() from its
 * U-Boot 2010.06 (drivers/usb/host/hiusb/hiusb-3521d.c and
 * hiusb-3520dv400.c, which differ in how they set the PHY's test-register
 * access bit), run by the legacy OHCI driver on "usb start" and "usb stop".
 */

#include <common.h>
#include <asm/io.h>
#include <asm/arch/platform.h>
#include <linux/delay.h>

#define IO_REG_USB2_CTRL	(CRG_REG_BASE + REG_USB2_CTRL)
#define USB2_BUS_CKEN		BIT(0)
#define USB2_OHCI48M_CKEN	BIT(1)
#define USB2_OHCI12M_CKEN	BIT(2)
#define USB2_HST_PHY_CKEN	BIT(4)
#define USB2_UTMI0_CKEN		BIT(5)
#define USB2_UTMI1_CKEN		BIT(6)
#define USB2_BUS_SRST_REQ	BIT(12)
#define USB2_UTMI0_SRST_REQ	BIT(13)
#define USB2_UTMI1_SRST_REQ	BIT(14)
#define USB2_HST_PHY_SYST_REQ	BIT(16)

#define IO_REG_USB2_PHY0	(CRG_REG_BASE + REG_USB2_PHY0)
#define USB_PHY0_REF_CKEN	BIT(0)
#define USB_PHY0_SRST_REQ	BIT(8)
#define USB_PHY0_SRST_TREQ	BIT(9)
#define USB_PHY1_SRST_TREQ	BIT(10)
#define USB_PHY0_TEST_SRST_REQ	BIT(11)
#define USB_PHY0_REFCLK_SEL	BIT(16)

#define IO_REG_USB2_CTRL0	(MISC_REG_BASE + REG_USB2_CTRL0)
#define WORDINTERFACE		BIT(0)
#define SS_BURST16_EN		BIT(9)

#define USB2_PHY_TEST_REG_ACCESS	BIT(20)

int usb_cpu_init(void)
{
	u32 reg;

	/* reset enable */
	reg = readl(IO_REG_USB2_CTRL);
	reg |= USB2_BUS_SRST_REQ | USB2_UTMI0_SRST_REQ | USB2_UTMI1_SRST_REQ |
	       USB2_HST_PHY_SYST_REQ;
	writel(reg, IO_REG_USB2_CTRL);
	udelay(200);

	reg = readl(IO_REG_USB2_PHY0);
	reg |= USB_PHY0_SRST_REQ | USB_PHY0_SRST_TREQ | USB_PHY1_SRST_TREQ |
	       USB_PHY0_TEST_SRST_REQ;
	writel(reg, IO_REG_USB2_PHY0);
	udelay(200);

	reg = readl(IO_REG_USB2_CTRL0);
	reg &= ~WORDINTERFACE;		/* 8 bit */
	reg &= ~SS_BURST16_EN;		/* 16 bit burst disable */
	writel(reg, IO_REG_USB2_CTRL0);
	udelay(100);

	/* for ssk usb storage ok */
	mdelay(20);

	/* open ref clock */
	reg = readl(IO_REG_USB2_PHY0);
	reg |= USB_PHY0_REF_CKEN;
	writel(reg, IO_REG_USB2_PHY0);
	udelay(100);

	/* cancel power on reset */
	reg = readl(IO_REG_USB2_PHY0);
	reg &= ~(USB_PHY0_SRST_REQ | USB_PHY0_TEST_SRST_REQ);
	writel(reg, IO_REG_USB2_PHY0);
	udelay(300);

	/* config type */
#ifdef CONFIG_TARGET_HI3520DV400
	writel(USB2_PHY_TEST_REG_ACCESS, MISC_REG_BASE + 0x10);
#else
	reg = readl(MISC_REG_BASE + 0x10);
	reg |= USB2_PHY_TEST_REG_ACCESS;
	writel(reg, MISC_REG_BASE + 0x10);
#endif
	udelay(2);

	/* config clock */
	writel(0xc, MISC_REG_BASE + 0x8018);
	mdelay(2);

	/* cancel port reset */
	reg = readl(IO_REG_USB2_PHY0);
	reg &= ~(USB_PHY0_SRST_TREQ | USB_PHY1_SRST_TREQ);
	writel(reg, IO_REG_USB2_PHY0);
	udelay(300);

	/* cancel control reset */
	reg = readl(IO_REG_USB2_CTRL);
	reg &= ~(USB2_BUS_SRST_REQ | USB2_UTMI0_SRST_REQ |
		 USB2_UTMI1_SRST_REQ | USB2_HST_PHY_SYST_REQ);
	reg |= USB2_BUS_CKEN | USB2_OHCI48M_CKEN | USB2_OHCI12M_CKEN |
	       USB2_HST_PHY_CKEN | USB2_UTMI0_CKEN | USB2_UTMI1_CKEN;
	writel(reg, IO_REG_USB2_CTRL);
	udelay(200);

	/* the vendor's usb_lowlevel_init() lets the PHY settle a second */
	mdelay(1000);

	return 0;
}

int usb_cpu_stop(void)
{
	u32 reg;

	reg = readl(IO_REG_USB2_PHY0);
	reg |= USB_PHY0_SRST_REQ | USB_PHY0_SRST_TREQ | USB_PHY1_SRST_TREQ |
	       USB_PHY0_TEST_SRST_REQ;
	writel(reg, IO_REG_USB2_PHY0);
	udelay(100);

	/* close clock */
	reg = readl(IO_REG_USB2_PHY0);
	reg &= ~(USB_PHY0_REFCLK_SEL | USB_PHY0_REF_CKEN);
	writel(reg, IO_REG_USB2_PHY0);
	udelay(300);

	/* close clock */
	reg = readl(IO_REG_USB2_CTRL);
	reg &= ~(USB2_BUS_CKEN | USB2_OHCI48M_CKEN | USB2_OHCI12M_CKEN |
		 USB2_HST_PHY_CKEN | USB2_UTMI0_CKEN | USB2_UTMI1_CKEN);
	writel(reg, IO_REG_USB2_CTRL);
	udelay(200);

	return 0;
}

int usb_cpu_init_fail(void)
{
	return usb_cpu_stop();
}

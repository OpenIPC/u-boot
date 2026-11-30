// SPDX-License-Identifier: GPL-2.0+
/*
 * USB3 (DWC3 xHCI) glue for Hi3536 V100, from the SDK's
 * drivers/usb/host/hiusb/hiusb-xhci-3536.c: the USB2 1-port PHY, the USB3
 * combo PHY and the controller's host mode.
 */

#include <common.h>
#include <asm/io.h>
#include <asm/arch/platform.h>
#include <usb.h>
#include <usb/xhci.h>
#include <linux/delay.h>

#define PERI_CRG46		(CRG_REG_BASE + 0xb8)
#define USB3_PHY_REF_CKEN	(1 << 0)
#define USB3_PHY_SRST_REQ2	(1 << 3)
#define USB3_BUS_CKEN		(1 << 8)
#define USB3_REF_CKEN		(1 << 9)
#define USB3_SUSPEND_CKEN	(1 << 10)
#define USB3_PIPE_CKEN		(1 << 11)
#define USB3_UTMI_CKEN		(1 << 12)
#define USB3_VCC_SRST_REQ2	(1 << 13)
#define PERI_CRG101		(CRG_REG_BASE + 0x194)	/* USB2 1-port PHY */
#define PERI_USB2_1P_PHY	(MISC_REG_BASE + 0x88)

#define GTXTHRCFG		0xc108
#define USB_TXPKTCNT_SEL	(1 << 29)
#define USB_TXPKTCNT		(3 << 24)
#define USB_MAX_TXBUTST_SIZE	(0x10 << 16)
#define GRXTHRCFG		0xc10c
#define USB_RXPKTCNT_SEL	(1 << 29)
#define USB_RXPKTCNT		(3 << 24)
#define USB_MAX_RXBUTST_SIZE	(0x10 << 16)
#define REG_GCTL		0xc110
#define PRTCAPDIR_HOST		(1 << 12)
#define PRTCAPDIR_MASK		((1 << 12) | (1 << 13))
#define REG_GUSB2PHYCFG0	0xc200
#define BIT_UTMI_ULPI		(1 << 4)
#define BIT_UTMI_8_16		(1 << 3)
#define REG_GUSB3PIPECTL0	0xc2c0
#define PCS_SSP_SOFT_RESET	(1 << 31)
#define USB3_PHY_SUSPEND_EN	(1 << 17)

int xhci_hcd_init(int index, struct xhci_hccr **hccr, struct xhci_hcor **hcor)
{
	if (!hccr || !hcor)
		return -EINVAL;

	*hccr = (struct xhci_hccr *)USB3_XHCI_REG_BASE;
	*hcor = (struct xhci_hcor *)((uintptr_t)*hccr +
			HC_LENGTH(xhci_readl(&(*hccr)->cr_capbase)));

	return 0;
}

void phy_hiusb_init(int index)
{
	unsigned int reg;

	/* USB2 1-port PHY: reset, out of power-on reset, clock, utmi */
	writel(0x301, PERI_CRG101);
	mdelay(1);
	writel(0x201, PERI_CRG101);
	mdelay(1);
	writel(0x0c26, PERI_USB2_1P_PHY);
	mdelay(1);
	writel(0x0, PERI_USB2_1P_PHY);
	mdelay(5);
	writel(0x1, PERI_CRG101);
	mdelay(1);

	/* USB3 combo PHY reference clock, then out of power-on reset */
	reg = readl(PERI_CRG46);
	reg |= USB3_PHY_REF_CKEN;
	writel(reg, PERI_CRG46);
	mdelay(100);

	reg = readl(PERI_CRG46);
	reg |= USB3_PHY_SRST_REQ2;
	writel(reg, PERI_CRG46);
	mdelay(100);

	/* controller clocks on, then usb3_vcc_srst_req de-asserted */
	reg = readl(PERI_CRG46);
	reg |= USB3_VCC_SRST_REQ2 | USB3_UTMI_CKEN | USB3_PIPE_CKEN |
	       USB3_SUSPEND_CKEN | USB3_REF_CKEN | USB3_BUS_CKEN |
	       USB3_PHY_SRST_REQ2 | USB3_PHY_REF_CKEN;
	writel(reg, PERI_CRG46);
	mdelay(100);

	reg = readl(PERI_CRG46);
	reg &= ~USB3_VCC_SRST_REQ2;
	writel(reg, PERI_CRG46);
	mdelay(100);

	reg = readl(USB3_XHCI_REG_BASE + REG_GUSB3PIPECTL0);
	reg |= PCS_SSP_SOFT_RESET;
	writel(reg, USB3_XHCI_REG_BASE + REG_GUSB3PIPECTL0);

	/* USB2 PHY: UTMI, 8 bit */
	reg = readl(USB3_XHCI_REG_BASE + REG_GUSB2PHYCFG0);
	reg &= ~(BIT_UTMI_ULPI | BIT_UTMI_8_16);
	writel(reg, USB3_XHCI_REG_BASE + REG_GUSB2PHYCFG0);
	mdelay(20);

	reg = readl(USB3_XHCI_REG_BASE + REG_GCTL);
	reg &= ~PRTCAPDIR_MASK;
	reg |= PRTCAPDIR_HOST;
	writel(reg, USB3_XHCI_REG_BASE + REG_GCTL);

	/* USB3 PHY hard macro out of reset */
	reg = readl(PERI_CRG46);
	reg &= ~USB3_PHY_SRST_REQ2;
	writel(reg, PERI_CRG46);
	mdelay(100);

	reg = readl(USB3_XHCI_REG_BASE + REG_GUSB3PIPECTL0);
	reg &= ~(PCS_SSP_SOFT_RESET | USB3_PHY_SUSPEND_EN);
	writel(reg, USB3_XHCI_REG_BASE + REG_GUSB3PIPECTL0);
	mdelay(100);

	writel(USB_TXPKTCNT_SEL | USB_TXPKTCNT | USB_MAX_TXBUTST_SIZE,
	       USB3_XHCI_REG_BASE + GTXTHRCFG);
	writel(USB_RXPKTCNT_SEL | USB_RXPKTCNT | USB_MAX_RXBUTST_SIZE,
	       USB3_XHCI_REG_BASE + GRXTHRCFG);
	mdelay(20);
}

void xhci_hcd_stop(int index)
{
	writel(readl(PERI_CRG46) | USB3_VCC_SRST_REQ2, PERI_CRG46);
	mdelay(500);
}

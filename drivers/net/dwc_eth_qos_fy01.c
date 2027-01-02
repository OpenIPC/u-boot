// SPDX-License-Identifier: GPL-2.0+
/*
 * Molchip FY01's glue for the DWC Ethernet QoS driver: the MAC's clocks and
 * its interface select, the embedded 10/100 PHY's clock, or an external
 * PHY's pins and reset.
 *
 * Written from the MC6630 SDK's U-Boot, drivers/net/molchip_dwc_eth_qos.c,
 * a copy of this driver with the same glue built in.
 */

#include <common.h>
#include <clk.h>
#include <dm.h>
#include <log.h>
#include <net.h>
#include <phy.h>
#include <reset.h>
#include <asm/gpio.h>
#include <asm/io.h>
#include <asm/arch/fy01.h>
#include <linux/delay.h>

#include "dwc_eth_qos.h"

/* The AP's APB clock, as the first stage sets it */
#define FY_EQOS_CSR_CLK		100000000
#define FY_MDIO_CR_250_300	5

/* As an MC6830 recorder's own first stage sets them */
static void fy_eqos_rgmii_pads(void)
{
	static const u32 reg[] = {
		[6] = 0x00030004, [7] = 0x00030004, [8] = 0x00030004,
		[10] = 0x00030004, [11] = 0x00030004, [12] = 0x00070004,
		[22] = 0x00010004,
	};
	int i;

	for (i = 3; i <= 22; i++) {
		if (reg[i])
			clrsetbits_le32(FY_PAD_G2_REG(i), 0x000f000f, reg[i]);
		clrsetbits_le32(FY_PAD_G2_FUNC(i), 3, FY_PAD_G2_RGMII);
	}
}

static int fy_eqos_start_clks(struct udevice *dev)
{
	struct eqos_priv *eqos = dev_get_priv(dev);

	setbits_le32(FY_AHB_CLK, FY_AHB_CKG_GMAC);
	setbits_le32(FY_APB_CLK, FY_APB_CKG_GMAC_CSR);

	switch (eqos->config->interface(dev)) {
	case PHY_INTERFACE_MODE_MII:
		/* The embedded PHY, and how the block comes up */
		break;
	case PHY_INTERFACE_MODE_RMII:
		clrsetbits_le32(FY_AHB_CLK, FY_AHB_GMAC_IF_MASK,
				FY_AHB_GMAC_IF_RMII);
		writel(FY_GMAC_RMII, FY_APB_GMAC);
		break;
	case PHY_INTERFACE_MODE_RGMII:
		fy_eqos_rgmii_pads();
		setbits_le32(FY_ANA_CTRL, FY_ANA_EXT_PHY_PINS);
		setbits_le32(FY_EPHY_REF, BIT(0));
		clrsetbits_le32(FY_AHB_CLK, FY_AHB_GMAC_IF_MASK,
				FY_AHB_GMAC_IF_RGMII);
		writel(FY_GMAC_RGMII, FY_APB_GMAC);
		break;
	default:
		pr_err("unsupported phy-mode\n");
		return -EINVAL;
	}
	return 0;
}

static int fy_eqos_start_resets(struct udevice *dev)
{
	struct eqos_priv *eqos = dev_get_priv(dev);

	/*
	 * The PHY's reset takes its settings with it: only the first start
	 * does it, the one that goes on to connect and configure the PHY
	 */
	if (!eqos->phy) {
		if (eqos->config->interface(dev) == PHY_INTERFACE_MODE_RGMII) {
			setbits_le32(FY_ANA_CTRL, FY_ANA_EXT_PHY_RESET);
			mdelay(50);
			clrbits_le32(FY_ANA_CTRL, FY_ANA_EXT_PHY_RESET);
			mdelay(100);
		} else {
			fy_ephy_clk_reset();
		}
	}
	/* The caller waits for it to clear */
	setbits_le32(&eqos->dma_regs->mode, EQOS_DMA_MODE_SWR);
	return 0;
}

static ulong fy_eqos_get_tick_clk_rate(struct udevice *dev)
{
	return FY_EQOS_CSR_CLK;
}

static struct eqos_ops eqos_fy01_ops = {
	.eqos_inval_desc = eqos_inval_desc_generic,
	.eqos_flush_desc = eqos_flush_desc_generic,
	.eqos_inval_buffer = eqos_inval_buffer_generic,
	.eqos_flush_buffer = eqos_flush_buffer_generic,
	.eqos_probe_resources = eqos_null_ops,
	.eqos_remove_resources = eqos_null_ops,
	.eqos_stop_resets = eqos_null_ops,
	.eqos_start_resets = fy_eqos_start_resets,
	.eqos_stop_clks = eqos_null_ops,
	.eqos_start_clks = fy_eqos_start_clks,
	.eqos_calibrate_pads = eqos_null_ops,
	.eqos_disable_calibration = eqos_null_ops,
	.eqos_set_tx_clk_speed = eqos_null_ops,
	.eqos_get_enetaddr = eqos_null_ops,
	.eqos_get_tick_clk_rate = fy_eqos_get_tick_clk_rate,
};

struct eqos_config __maybe_unused eqos_fy01_config = {
	.reg_access_always_ok = false,
	.mdio_wait = 100,
	.swr_wait = 100,
	.config_mac = EQOS_MAC_RXQ_CTRL0_RXQ0EN_ENABLED_DCB,
	.config_mac_mdio = FY_MDIO_CR_250_300,
	.axi_bus_width = EQOS_AXI_WIDTH_64,
	.interface = dev_read_phy_mode,
	.ops = &eqos_fy01_ops,
};

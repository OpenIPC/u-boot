// SPDX-License-Identifier: GPL-2.0+
/*
 * RK3588 HDMI transmitter (Synopsys DW HDMI QP TX) with the Samsung HDPTX
 * PHY, TMDS only: a display device for the VOP2, enough for a boot logo.
 *
 * What it does is what Linux's DW HDMI QP driver does on a mode set
 * (drivers/gpu/drm/bridge/synopsys/dw-hdmi-qp.c and
 * drivers/gpu/drm/rockchip/dw_hdmi_qp-rockchip.c, v6.18):
 *   Copyright (c) 2021-2022 Rockchip Electronics Co., Ltd.
 *   Copyright (c) 2024 Collabora Ltd.
 *   Author: Algea Cao <algea.cao@rock-chips.com>
 *   Author: Cristian Ciocaltea <cristian.ciocaltea@collabora.com>
 * the GRF's I/O set-up, the controller's init, then on enable the PHY,
 * HDCP 2 bypassed, HDMI or DVI and the AVI InfoFrame. The video timing
 * is not programmed here: the controller follows the VOP2's syncs, and
 * the PHY's PLL, set by the VOP2 through the clock, is the pixel clock.
 *
 * No EDID: the mode is the one the VOP2 was asked for (bootlogo's
 * $dispmode), and the hot-plug state is only reported.
 */
#include <clk.h>
#include <display.h>
#include <dm.h>
#include <edid.h>
#include <generic-phy.h>
#include <regmap.h>
#include <syscon.h>
#include <dm/device_compat.h>
#include <asm/gpio.h>
#include <asm/io.h>
#include <linux/bitops.h>
#include <linux/delay.h>

/* DW HDMI QP registers (Linux's dw-hdmi-qp.h) */
#define TIMER_BASE_CONFIG0		0x80
#define I2CM_FM_SCL_CONFIG0		0xe4
#define I2CM_CONTROL0			0xec
#define I2CM_INTERFACE_CONTROL0		0xf4
#define I2CM_FM_EN			BIT(0)
#define HDCP2LOGIC_CONFIG0		0x8e0
#define HDCP2_BYPASS			BIT(0)
#define LINK_CONFIG0			0x968
#define OPMODE_DVI			BIT(4)
#define PKTSCHED_PKT_CONFIG1		0xa9c
#define PKTSCHED_AVI_FIELDRATE		BIT(12)
#define PKTSCHED_PKT_EN			0xaa8
#define PKTSCHED_AVI_TX_EN		BIT(13)
#define PKTSCHED_GCP_TX_EN		BIT(3)
#define PKT_AVI_CONTENTS0		0xbe0
#define PKT_AVI_CONTENTS1		0xbe4
#define MAINUNIT_0_INT_MASK_N		0x3014
#define MAINUNIT_1_INT_MASK_N		0x3024
#define MAINUNIT_1_INT_CLEAR		0x3028
#define I2CM_NACK_RCVD_CLEAR		BIT(2)
#define I2CM_OP_DONE_CLEAR		BIT(0)

/* GRFs (Linux's dw_hdmi_qp-rockchip.c) */
#define RK3588_GRF_SOC_CON2		0x0308
#define RK3588_HDMI0_HPD_INT_MSK	BIT(13)
#define RK3588_HDMI0_HPD_INT_CLR	BIT(12)
#define RK3588_HDMI1_HPD_INT_MSK	BIT(15)
#define RK3588_HDMI1_HPD_INT_CLR	BIT(14)
#define RK3588_GRF_SOC_CON7		0x031c
#define RK3588_HPD_HDMI0_IO_EN_MASK	BIT(12)
#define RK3588_HPD_HDMI1_IO_EN_MASK	BIT(13)
#define RK3588_GRF_SOC_STATUS1		0x0384
#define RK3588_HDMI0_LEVEL_INT		BIT(16)
#define RK3588_HDMI1_LEVEL_INT		BIT(24)
#define RK3588_GRF_VO1_CON3		0x000c
#define RK3588_GRF_VO1_CON6		0x0018
#define RK3588_SCLIN_MASK		BIT(9)
#define RK3588_SDAIN_MASK		BIT(10)
#define RK3588_MODE_MASK		BIT(11)
#define RK3588_I2S_SEL_MASK		BIT(13)
#define RK3588_GRF_VO1_CON9		0x0024
#define RK3588_HDMI0_GRANT_SEL		BIT(10)
#define RK3588_HDMI1_GRANT_SEL		BIT(12)

/* a write-masked GRF bit: the mask in the upper half */
#define WM16(bit, val)			((bit) << 16 | ((val) ? (bit) : 0))

/* the controllers by their register base, as Linux numbers them */
static const ulong rk3588_hdmi_qp_port_ids[] = { 0xfde80000, 0xfdea0000 };

struct rk3588_hdmi_qp_priv {
	void __iomem *regs;
	struct regmap *grf;
	struct regmap *vo_grf;
	struct phy phy;
	struct clk_bulk clks;
	struct gpio_desc enable_gpio;
	int port_id;
	bool phy_on;
};

static void hdmi_qp_write(struct rk3588_hdmi_qp_priv *priv, u32 val, int reg)
{
	writel(val, priv->regs + reg);
}

static void hdmi_qp_mod(struct rk3588_hdmi_qp_priv *priv, u32 data, u32 mask,
			int reg)
{
	clrsetbits_le32(priv->regs + reg, mask, data & mask);
}

static void rk3588_hdmi_qp_io_init(struct rk3588_hdmi_qp_priv *priv)
{
	bool hdmi1 = priv->port_id;

	regmap_write(priv->vo_grf, hdmi1 ? RK3588_GRF_VO1_CON6 :
		     RK3588_GRF_VO1_CON3,
		     WM16(RK3588_SCLIN_MASK, 1) | WM16(RK3588_SDAIN_MASK, 1) |
		     WM16(RK3588_MODE_MASK, 1) | WM16(RK3588_I2S_SEL_MASK, 1));
	regmap_write(priv->grf, RK3588_GRF_SOC_CON7,
		     WM16(RK3588_HPD_HDMI0_IO_EN_MASK, 1) |
		     WM16(RK3588_HPD_HDMI1_IO_EN_MASK, 1));
	regmap_write(priv->vo_grf, RK3588_GRF_VO1_CON9,
		     hdmi1 ? WM16(RK3588_HDMI1_GRANT_SEL, 1) :
			     WM16(RK3588_HDMI0_GRANT_SEL, 1));
	/* no interrupts in U-Boot: hot-plug masked */
	regmap_write(priv->grf, RK3588_GRF_SOC_CON2,
		     hdmi1 ? WM16(RK3588_HDMI1_HPD_INT_MSK, 1) :
			     WM16(RK3588_HDMI0_HPD_INT_MSK, 1));
}

static void rk3588_hdmi_qp_init_hw(struct rk3588_hdmi_qp_priv *priv)
{
	hdmi_qp_write(priv, 0, MAINUNIT_0_INT_MASK_N);
	hdmi_qp_write(priv, 0, MAINUNIT_1_INT_MASK_N);
	hdmi_qp_write(priv, 428571429, TIMER_BASE_CONFIG0);

	/* Software reset of the DDC master */
	hdmi_qp_write(priv, 0x01, I2CM_CONTROL0);
	hdmi_qp_write(priv, 0x085c085c, I2CM_FM_SCL_CONFIG0);
	hdmi_qp_mod(priv, 0, I2CM_FM_EN, I2CM_INTERFACE_CONTROL0);
	hdmi_qp_write(priv, I2CM_OP_DONE_CLEAR | I2CM_NACK_RCVD_CLEAR,
		      MAINUNIT_1_INT_CLEAR);
}

static bool rk3588_hdmi_qp_hpd(struct rk3588_hdmi_qp_priv *priv)
{
	u32 val = 0;

	regmap_read(priv->grf, RK3588_GRF_SOC_STATUS1, &val);
	return val & (priv->port_id ? RK3588_HDMI1_LEVEL_INT :
				      RK3588_HDMI0_LEVEL_INT);
}

/*
 * The AVI InfoFrame of an RGB picture, full range: the CEA mode's VIC and
 * picture aspect (2: 16:9). The controller takes the header's version and
 * length, then the checksum and data bytes, four to a register
 * (dw_hdmi_qp_config_avi_infoframe()).
 */
static void rk3588_hdmi_qp_avi(struct rk3588_hdmi_qp_priv *priv, u8 vic,
			       u8 aspect)
{
	u8 buf[17] = { 0x82, 0x02, 13 };
	u8 sum = 0;
	u32 val;
	int i, j;

	buf[4] = 0x00;				/* PB1: RGB, no bars, no scan info */
	buf[5] = aspect << 4 | 0x08;		/* PB2: picture aspect, active = picture */
	buf[6] = 0x02 << 2;			/* PB3: full-range RGB */
	buf[7] = vic;				/* PB4 */
	for (i = 0; i < sizeof(buf); i++)
		sum += buf[i];
	buf[3] = 0x100 - sum;

	hdmi_qp_write(priv, buf[1] << 8 | buf[2] << 16, PKT_AVI_CONTENTS0);
	for (i = 0; i < 4; i++) {
		val = 0;
		for (j = 0; j < 4 && i * 4 + j < 14; j++)
			val |= buf[i * 4 + j + 3] << (8 * j);
		hdmi_qp_write(priv, val, PKT_AVI_CONTENTS1 + i * 4);
	}

	hdmi_qp_mod(priv, 0, PKTSCHED_AVI_FIELDRATE, PKTSCHED_PKT_CONFIG1);
	hdmi_qp_mod(priv, PKTSCHED_AVI_TX_EN | PKTSCHED_GCP_TX_EN,
		    PKTSCHED_AVI_TX_EN | PKTSCHED_GCP_TX_EN, PKTSCHED_PKT_EN);
}

/* the CEA-861 VIC of a timing, 0 for a VESA (DVI) mode */
static u8 rk3588_hdmi_qp_vic(const struct display_timing *t)
{
	static const struct {
		u32 clock;
		u16 w, h, htotal;
		u8 vic;
	} cea[] = {
		{ 74250000, 1280, 720, 1650, 4 },	/* 720p60 */
		{ 74250000, 1280, 720, 1980, 19 },	/* 720p50 */
		{ 148500000, 1920, 1080, 2200, 16 },	/* 1080p60 */
		{ 148500000, 1920, 1080, 2640, 31 },	/* 1080p50 */
	};
	u32 htotal = t->hactive.typ + t->hfront_porch.typ +
		     t->hback_porch.typ + t->hsync_len.typ;
	int i;

	for (i = 0; i < ARRAY_SIZE(cea); i++)
		if (t->pixelclock.typ == cea[i].clock &&
		    t->hactive.typ == cea[i].w && t->vactive.typ == cea[i].h &&
		    htotal == cea[i].htotal)
			return cea[i].vic;
	return 0;
}

static int rk3588_hdmi_qp_enable(struct udevice *dev, int panel_bpp,
				 const struct display_timing *timing)
{
	struct rk3588_hdmi_qp_priv *priv = dev_get_priv(dev);
	u8 vic = rk3588_hdmi_qp_vic(timing);
	bool hdmi = timing->hdmi_monitor && vic;
	int ret;

	if (dm_gpio_is_valid(&priv->enable_gpio))
		dm_gpio_set_value(&priv->enable_gpio, 1);

	dev_dbg(dev, "%s %ux%u, hot-plug %s\n", hdmi ? "HDMI" : "DVI",
		timing->hactive.typ, timing->vactive.typ,
		rk3588_hdmi_qp_hpd(priv) ? "high" : "low");

	/* the PLL runs already: the VOP2 set its rate (the pixel clock) */
	ret = generic_phy_power_on(&priv->phy);
	if (ret) {
		dev_err(dev, "PHY did not start: %d\n", ret);
		return ret;
	}
	priv->phy_on = true;

	hdmi_qp_mod(priv, HDCP2_BYPASS, HDCP2_BYPASS, HDCP2LOGIC_CONFIG0);
	hdmi_qp_mod(priv, hdmi ? 0 : OPMODE_DVI, OPMODE_DVI, LINK_CONFIG0);
	if (hdmi)
		rk3588_hdmi_qp_avi(priv, vic, 2);

	return 0;
}

static int rk3588_hdmi_qp_read_timing(struct udevice *dev,
				      struct display_timing *timing)
{
	/* no EDID: the VOP2 brings the mode (bootlogo's $dispmode) */
	return -ENOSYS;
}

static int rk3588_hdmi_qp_of_to_plat(struct udevice *dev)
{
	struct rk3588_hdmi_qp_priv *priv = dev_get_priv(dev);
	fdt_addr_t base = dev_read_addr(dev);
	int i;

	if (base == FDT_ADDR_T_NONE)
		return -EINVAL;
	priv->regs = (void __iomem *)base;

	priv->port_id = -ENODEV;
	for (i = 0; i < ARRAY_SIZE(rk3588_hdmi_qp_port_ids); i++)
		if (base == rk3588_hdmi_qp_port_ids[i])
			priv->port_id = i;
	if (priv->port_id < 0) {
		dev_err(dev, "not one of the RK3588's HDMI controllers\n");
		return -ENODEV;
	}

	priv->grf = syscon_regmap_lookup_by_phandle(dev, "rockchip,grf");
	if (IS_ERR(priv->grf))
		return PTR_ERR(priv->grf);
	priv->vo_grf = syscon_regmap_lookup_by_phandle(dev, "rockchip,vo-grf");
	if (IS_ERR(priv->vo_grf))
		return PTR_ERR(priv->vo_grf);

	return 0;
}

static int rk3588_hdmi_qp_probe(struct udevice *dev)
{
	struct rk3588_hdmi_qp_priv *priv = dev_get_priv(dev);
	int ret;

	ret = generic_phy_get_by_index(dev, 0, &priv->phy);
	if (ret) {
		dev_err(dev, "no PHY: %d\n", ret);
		return ret;
	}

	/* pclk, earc, ref, aud, hdp, hclk_vo1 */
	ret = clk_get_bulk(dev, &priv->clks);
	if (ret) {
		dev_err(dev, "no clocks: %d\n", ret);
		return ret;
	}
	ret = clk_enable_bulk(&priv->clks);
	if (ret) {
		dev_err(dev, "clocks not enabled: %d\n", ret);
		clk_release_bulk(&priv->clks);
		return ret;
	}

	gpio_request_by_name(dev, "enable-gpios", 0, &priv->enable_gpio,
			     GPIOD_IS_OUT);

	rk3588_hdmi_qp_io_init(priv);
	rk3588_hdmi_qp_init_hw(priv);

	return 0;
}

/* Before Linux (DM_FLAG_OS_PREPARE): the PHY off, the lanes quiet */
static int rk3588_hdmi_qp_remove(struct udevice *dev)
{
	struct rk3588_hdmi_qp_priv *priv = dev_get_priv(dev);

	if (priv->phy_on)
		generic_phy_power_off(&priv->phy);
	priv->phy_on = false;
	clk_release_bulk(&priv->clks);
	return 0;
}

static const struct dm_display_ops rk3588_hdmi_qp_ops = {
	.read_timing = rk3588_hdmi_qp_read_timing,
	.enable = rk3588_hdmi_qp_enable,
};

static const struct udevice_id rk3588_hdmi_qp_ids[] = {
	{ .compatible = "rockchip,rk3588-dw-hdmi-qp" },
	{ }
};

U_BOOT_DRIVER(rk3588_hdmi_qp) = {
	.name = "rk3588_hdmi_qp",
	.id = UCLASS_DISPLAY,
	.of_match = rk3588_hdmi_qp_ids,
	.ops = &rk3588_hdmi_qp_ops,
	.of_to_plat = rk3588_hdmi_qp_of_to_plat,
	.probe = rk3588_hdmi_qp_probe,
	.remove = rk3588_hdmi_qp_remove,
	.priv_auto = sizeof(struct rk3588_hdmi_qp_priv),
	/* without VIDEO_REMOVE the picture stays on for the OS */
	.flags = CONFIG_IS_ENABLED(VIDEO_REMOVE) ? DM_FLAG_OS_PREPARE : 0,
};

// SPDX-License-Identifier: GPL-2.0+
/*
 * RK3588 VOP2: the RK3568 driver's video port, overlay and Esmart window
 * (rk_vop2.c), with what the RK3588 does differently for its HDMI
 * outputs, as Linux's rockchip_drm_vop2.c and rockchip_vop2_reg.c (v6.18)
 * have it:
 *
 * - the VOP's own power domains (SYS_PD_CTRL), all on;
 * - the interface: DSP_IF_EN (enable and the port mux), DSP_IF_CTRL (the
 *   interface's pixel and data clock dividers), the port's CLK_CTRL (the
 *   core clock divider), the VOP GRF's HDMI enable and the VO1 GRF's sync
 *   polarities. An HDMI port runs 4 pixels per core clock: dclk is the
 *   pixel clock, the core dclk / 4, the interface's pixel clock dclk / 2
 *   and its data clock dclk / 4 (rk3588_calc_cru_cfg());
 * - the pixel clock from the HDMI PHY's PLL (pll_hdmiphy0): DCLK_VOPn is
 *   switched to it and the PLL set to the pixel clock, which also makes
 *   it the TMDS clock.
 *
 * One window per port: Esmart0 on VP0, outside the switchable domains.
 * HDMI0 is on VP0 on the boards this is for (Orange Pi 5 Plus).
 */
#include <clk.h>
#include <display.h>
#include <dm.h>
#include <regmap.h>
#include <syscon.h>
#include <video.h>
#include <vsprintf.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <dm/device_compat.h>
#include <dt-bindings/clock/rockchip,rk3588-cru.h>
#include <dt-bindings/soc/rockchip,vop2.h>
#include <linux/bitfield.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include "rk_vop2.h"

DECLARE_GLOBAL_DATA_PTR;

/* VOP2 system registers (Linux's rockchip_drm_vop2.h) */
#define RK3568_DSP_IF_EN			0x028
#define RK3568_DSP_IF_CTRL			0x02c
#define RK3568_DSP_IF_POL			0x030
#define RK3588_SYS_PD_CTRL			0x034
#define RK3588_SYS_DSP_INFACE_EN_HDMI0		BIT(3)
#define RK3588_SYS_DSP_INFACE_EN_HDMI1		BIT(5)
#define RK3588_SYS_DSP_INFACE_EN_EDP_HDMI0_MUX	GENMASK(17, 16)
#define RK3588_SYS_DSP_INFACE_EN_EDP_HDMI1_MUX	GENMASK(19, 18)
#define RK3588_DSP_IF_EDP_HDMI0_DCLK_DIV	GENMASK(17, 16)
#define RK3588_DSP_IF_EDP_HDMI0_PCLK_DIV	GENMASK(18, 18)
#define RK3588_DSP_IF_EDP_HDMI1_DCLK_DIV	GENMASK(21, 20)
#define RK3588_DSP_IF_EDP_HDMI1_PCLK_DIV	GENMASK(22, 22)
#define RK3568_DSP_IF_POL__CFG_DONE_IMD		BIT(28)
/* a video port's clock dividers, from its DSP_CTRL */
#define RK3588_VP_CLK_CTRL			0x0c
#define RK3588_VP_CLK_CTRL__DCLK_CORE_DIV	GENMASK(1, 0)
#define RK3588_VP_CLK_CTRL__DCLK_OUT_DIV	GENMASK(3, 2)
#define VOP2_PD_CLUSTER0			BIT(0)
#define VOP2_PD_CLUSTER1			BIT(1)
#define VOP2_PD_CLUSTER2			BIT(2)
#define VOP2_PD_CLUSTER3			BIT(3)
#define VOP2_PD_ESMART				BIT(7)

/* GRFs */
#define RK3588_GRF_VOP_CON2			0x08
#define RK3588_GRF_VO1_CON0			0x00

/* HDMI: dclk = pixel clock; core dclk / 4, if pixclk / 2, if dclk / 4 */
#define HDMI_DCLK_CORE_DIV			2	/* log2 */
#define HDMI_IF_PIXCLK_DIV			1
#define HDMI_IF_DCLK_DIV			2

#define WM16(mask, val)				((mask) << 16 | ((val) & (mask)))

/*
 * rk_vop2.c's overlay leaves every layer but the first on window 0 and
 * the fourth port's mixer at 8. Linux keeps OVL_LAYER_SEL a permutation
 * (no window on two layers) and sets the RK3588's PORT3_MUX to 7 ("fixed
 * value for rk3588", rk3568_vop2_setup_layer_mixer()): do the same, the
 * port's window staying on layer 0.
 */
#define RK3588_OVL_PORT_SET__PORT3_MUX		GENMASK(15, 12)

static void rk3588_overlay_fixup(struct rk_vop2_priv *priv)
{
	struct rk3568_vop_overlay *ovl = priv->regs + VOP2_OVERLAY_OFFSET;
	u32 port_sel = readl(&ovl->port_sel);
	u32 layer_sel = readl(&ovl->layer_sel);
	u32 win = layer_sel & 0x7;
	int id, n = 1;

	port_sel &= ~RK3588_OVL_PORT_SET__PORT3_MUX;
	port_sel |= FIELD_PREP(RK3588_OVL_PORT_SET__PORT3_MUX, 7);

	layer_sel = win;
	for (id = 0; id < 8; id++)
		if (id != win)
			layer_sel |= id << (4 * n++);

	writel(port_sel, &ovl->port_sel);
	writel(layer_sel, &ovl->layer_sel);
}

static void rk3588_enable_output(struct udevice *dev, enum vop_modes mode,
				 u32 port)
{
	struct rk_vop2_priv *priv = dev_get_priv(dev);
	struct rk3568_vop_post *post = priv->regs + VOP2_POST_OFFSET(port);
	u32 die, div, dip;

	if (mode != VOP_MODE_HDMI ||
	    (priv->ep_id != ROCKCHIP_VOP2_EP_HDMI0 &&
	     priv->ep_id != ROCKCHIP_VOP2_EP_HDMI1)) {
		dev_err(dev, "output %d: only HDMI\n", priv->ep_id);
		return;
	}

	die = readl(priv->regs + RK3568_DSP_IF_EN);
	div = readl(priv->regs + RK3568_DSP_IF_CTRL);
	dip = readl(priv->regs + RK3568_DSP_IF_POL);

	if (priv->ep_id == ROCKCHIP_VOP2_EP_HDMI0) {
		div &= ~(RK3588_DSP_IF_EDP_HDMI0_DCLK_DIV |
			 RK3588_DSP_IF_EDP_HDMI0_PCLK_DIV);
		div |= FIELD_PREP(RK3588_DSP_IF_EDP_HDMI0_DCLK_DIV,
				  HDMI_IF_DCLK_DIV) |
		       FIELD_PREP(RK3588_DSP_IF_EDP_HDMI0_PCLK_DIV,
				  HDMI_IF_PIXCLK_DIV);
		die &= ~RK3588_SYS_DSP_INFACE_EN_EDP_HDMI0_MUX;
		die |= RK3588_SYS_DSP_INFACE_EN_HDMI0 |
		       FIELD_PREP(RK3588_SYS_DSP_INFACE_EN_EDP_HDMI0_MUX, port);
		regmap_write(priv->vop_grf, RK3588_GRF_VOP_CON2,
			     WM16(BIT(1), BIT(1)));
	} else {
		div &= ~(RK3588_DSP_IF_EDP_HDMI1_DCLK_DIV |
			 RK3588_DSP_IF_EDP_HDMI1_PCLK_DIV);
		div |= FIELD_PREP(RK3588_DSP_IF_EDP_HDMI1_DCLK_DIV,
				  HDMI_IF_DCLK_DIV) |
		       FIELD_PREP(RK3588_DSP_IF_EDP_HDMI1_PCLK_DIV,
				  HDMI_IF_PIXCLK_DIV);
		die &= ~RK3588_SYS_DSP_INFACE_EN_EDP_HDMI1_MUX;
		die |= RK3588_SYS_DSP_INFACE_EN_HDMI1 |
		       FIELD_PREP(RK3588_SYS_DSP_INFACE_EN_EDP_HDMI1_MUX, port);
		regmap_write(priv->vop_grf, RK3588_GRF_VOP_CON2,
			     WM16(BIT(4), BIT(4)));
	}
	dip |= RK3568_DSP_IF_POL__CFG_DONE_IMD;

	rk3588_overlay_fixup(priv);

	writel(FIELD_PREP(RK3588_VP_CLK_CTRL__DCLK_CORE_DIV, HDMI_DCLK_CORE_DIV),
	       (void *)post + RK3588_VP_CLK_CTRL);
	writel(die, priv->regs + RK3568_DSP_IF_EN);
	writel(div, priv->regs + RK3568_DSP_IF_CTRL);
	writel(dip, priv->regs + RK3568_DSP_IF_POL);
}

/*
 * The HDMI syncs' polarities are in the VO1 GRF, one bit each for a
 * negative sync (rk3588_get_hdmi_pol()): the opposite of rk_vop2.c's
 * "positive" bits.
 */
static void rk3588_set_pin_polarity(struct udevice *dev, enum vop_modes mode,
				    u32 polarity)
{
	struct rk_vop2_priv *priv = dev_get_priv(dev);
	u32 val = 0;

	if (mode != VOP_MODE_HDMI)
		return;
	if (!(polarity & BIT(0)))	/* HSYNC_POSITIVE */
		val |= BIT(0);
	if (!(polarity & BIT(1)))	/* VSYNC_POSITIVE */
		val |= BIT(1);

	if (priv->ep_id == ROCKCHIP_VOP2_EP_HDMI1)
		regmap_write(priv->vo1_grf, RK3588_GRF_VO1_CON0,
			     WM16(GENMASK(8, 7), val << 7));
	else
		regmap_write(priv->vo1_grf, RK3588_GRF_VO1_CON0,
			     WM16(GENMASK(6, 5), val << 5));
}

/*
 * Up to 600 MHz, an HDMI port's dclk is the HDMI PHY's PLL, at the pixel
 * clock: the PLL is set (which starts it, hdptx), then DCLK_VOPn switched
 * to it (clk_rk3588.c knows the PLL by its name, hdmiphypll_clk<n>).
 * Without that clock in the device tree, the CRU's PLLs.
 */
static int rk3588_set_dclk(struct udevice *dev, struct clk *dclk, int port,
			   ulong rate)
{
	struct rk_vop2_priv *priv = dev_get_priv(dev);
	const char *name = priv->ep_id == ROCKCHIP_VOP2_EP_HDMI1 ?
			   "pll_hdmiphy1" : "pll_hdmiphy0";
	struct clk pll;
	long ret;

	if (priv->ep_id != ROCKCHIP_VOP2_EP_HDMI0 &&
	    priv->ep_id != ROCKCHIP_VOP2_EP_HDMI1)
		return clk_set_rate(dclk, rate);

	ret = clk_get_by_name(dev, name, &pll);
	if (ret) {
		dev_warn(dev, "no %s (%ld): the pixel clock from the CRU\n",
			 name, ret);
		return clk_set_rate(dclk, rate);
	}

	ret = clk_set_rate(&pll, rate);
	if (ret < 0) {
		dev_err(dev, "%s at %lu Hz: %ld\n", name, rate, ret);
		return ret;
	}
	ret = clk_set_parent(dclk, &pll);
	if (ret) {
		dev_err(dev, "dclk_vp%d from %s: %ld\n", port, name, ret);
		return ret;
	}
	priv->dclk_from_phy = true;

	return rate;
}

/*
 * Back to the CRU's dclk_vopN_src, as Linux does when it turns a port off
 * (vop2_crtc_atomic_disable()): the PHY's PLL stops before Linux.
 * clk_rk3588.c takes any parent not named hdmiphypll_clk<n> for the
 * source.
 */
static void rk3588_restore_dclk(struct udevice *dev)
{
	struct rk_vop2_priv *priv = dev_get_priv(dev);
	static const ulong src[] = { DCLK_VOP0_SRC, DCLK_VOP1_SRC,
				     DCLK_VOP2_SRC };
	char name[9];
	struct clk dclk, parent;

	if (!priv->dclk_from_phy || priv->vp >= ARRAY_SIZE(src))
		return;
	snprintf(name, sizeof(name), "dclk_vp%d", priv->vp);
	if (clk_get_by_name(dev, name, &dclk))
		return;
	parent = dclk;
	parent.id = src[priv->vp];
	clk_set_parent(&dclk, &parent);
	priv->dclk_from_phy = false;
}

static int rk3588_vop2_initialize(struct udevice *dev)
{
	struct rk_vop2_priv *priv = dev_get_priv(dev);
	struct rk3568_vop_sysctrl *sysctrl = priv->regs + VOP2_SYSREG_OFFSET;

	priv->vop_grf = syscon_regmap_lookup_by_phandle(dev, "rockchip,vop-grf");
	if (IS_ERR(priv->vop_grf))
		return PTR_ERR(priv->vop_grf);
	priv->vo1_grf = syscon_regmap_lookup_by_phandle(dev, "rockchip,vo1-grf");
	if (IS_ERR(priv->vo1_grf))
		return PTR_ERR(priv->vo1_grf);

	/* the VOP's own domains, all on (rk3588_vop2_power_domain_enable_all()) */
	clrbits_le32(priv->regs + RK3588_SYS_PD_CTRL,
		     VOP2_PD_CLUSTER0 | VOP2_PD_CLUSTER1 | VOP2_PD_CLUSTER2 |
		     VOP2_PD_CLUSTER3 | VOP2_PD_ESMART);
	udelay(10);

	writel(M_GLOBAL_REGDONE, &sysctrl->reg_cfg_done);

	/* Disable auto gating: the picture shifts with a window enabled */
	clrsetbits_le32(&sysctrl->autogating_ctrl, M_AUTO_GATING,
			V_AUTO_GATING(0));

	return 0;
}

/*
 * The window off and the dclk back on the CRU: before Linux
 * (VIDEO_REMOVE), so that Linux's VOP2 driver starts from a port that
 * reads no memory (no IOMMU fault on a frame buffer it does not map), and
 * after a probe that failed past enabling them (rk_vop2.c).
 */
static void rk3588_vop_disable(struct udevice *dev)
{
	struct rk_vop2_priv *priv = dev_get_priv(dev);
	struct rk3568_vop_sysctrl *sysctrl;
	struct rk3568_vop_esmart *esmart;

	if (priv->regs && priv->layer >= ROCKCHIP_VOP2_ESMART0) {
		sysctrl = priv->regs + VOP2_SYSREG_OFFSET;
		esmart = priv->regs + VOP2_ESMART_OFFSET(priv->layer - 4);
		writel(0, &esmart->esmart_region0_mst_ctl);
		/* RK3588: a port's load bit takes its write-enable too */
		writel(M_GLOBAL_REGDONE | M_LOAD_GLOBAL(priv->vp) |
		       M_LOAD_GLOBAL(priv->vp) << 16, &sysctrl->reg_cfg_done);
		priv->layer = ROCKCHIP_VOP2_RESERVED;
	}
	rk3588_restore_dclk(dev);
}

static int rk3588_vop_remove(struct udevice *dev)
{
	if (CONFIG_IS_ENABLED(VIDEO_REMOVE))
		rk3588_vop_disable(dev);

	return 0;
}

static int rk3588_vop_probe(struct udevice *dev)
{
	struct rk_vop2_priv *priv = dev_get_priv(dev);
	int ret;

	/* Before relocation we don't need to do anything */
	if (!(gd->flags & GD_FLG_RELOC))
		return 0;

	priv->regs = dev_read_addr_ptr(dev);
	if (!priv->regs)
		return -EINVAL;

	ret = rk3588_vop2_initialize(dev);
	if (ret)
		return ret;

	return rk_vop2_probe(dev);
}

/*
 * The window of each port: Esmart0 (layer 2) on VP0, which needs none of
 * the VOP's power domains; Esmart1 to 3 (layers 3, 6, 7) on the others.
 */
static struct rkvop2_platdata rk3588_platdata = {
	.delay = 20,
	.bg_dly = {54, 54, 52, 52},
	.vp_lyr = {2, 3, 6, 7},
	.layers = {ROCKCHIP_VOP2_CLUSTER0, ROCKCHIP_VOP2_CLUSTER1,
		   ROCKCHIP_VOP2_ESMART0, ROCKCHIP_VOP2_ESMART1,
		   ROCKCHIP_VOP2_CLUSTER2, ROCKCHIP_VOP2_CLUSTER3,
		   ROCKCHIP_VOP2_ESMART2, ROCKCHIP_VOP2_ESMART3},
};

static struct rkvop2_driverdata rk3588_driverdata = {
	.features = VOP_FEATURE_OUTPUT_10BIT,
	.set_pin_polarity = rk3588_set_pin_polarity,
	.enable_output = rk3588_enable_output,
	.set_dclk = rk3588_set_dclk,
	.disable = rk3588_vop_disable,
	.platdata = &rk3588_platdata,
};

static const struct udevice_id rk3588_vop_ids[] = {
	{ .compatible = "rockchip,rk3588-vop",
	  .data = (ulong)&rk3588_driverdata },
	{ }
};

static const struct video_ops rk3588_vop_ops = {
};

U_BOOT_DRIVER(rk3588_vop) = {
	.name	= "rk3588_vop",
	.id	= UCLASS_VIDEO,
	.of_match = rk3588_vop_ids,
	.ops	= &rk3588_vop_ops,
	.bind	= rk_vop2_bind,
	.probe	= rk3588_vop_probe,
	.remove = rk3588_vop_remove,
	.priv_auto = sizeof(struct rk_vop2_priv),
#if CONFIG_IS_ENABLED(VIDEO_REMOVE)
	.flags = DM_FLAG_PRE_RELOC | DM_FLAG_OS_PREPARE,
#else
	.flags = DM_FLAG_PRE_RELOC,
#endif
};

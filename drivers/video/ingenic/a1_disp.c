// SPDX-License-Identifier: GPL-2.0+
/*
 * Ingenic A1 display for a boot logo: the VDE's GUI layer on HDMI
 * (DesignWare TX, Innosilicon PHY) and on the VGA DAC.
 */
#include <common.h>
#include <a1_disp.h>
#include <cpu_func.h>
#include <dw_hdmi.h>
#include <fdtdec.h>
#include <media_bus_format.h>
#include <asm/addrspace.h>
#include <asm/gpio.h>
#include <asm/io.h>
#include <asm/arch/base.h>
#include <asm/arch/cpm.h>
#include <linux/delay.h>
#include <linux/iopoll.h>

#define IO(addr)		((void __iomem *)(ulong)(addr))
#define VDE			IO(VDE_BASE)
#define HDMI			IO(HDMI_BASE)
#define CPM			IO(CPM_BASE)
#define PHY			IO(0xb0075000)
#define DAC			IO(0xb0076000)

#define CPM_HDMI_LINK_OFF	BIT(11)
#define CPM_PLL_ENABLE		BIT(0)
#define CPM_PLL_STABLE		BIT(3)
#define CPM_CDR_VPLL		(2 << 30)
#define CPM_CDR_CE		BIT(29)
#define CPM_CDR_BUSY		BIT(28)
#define CPM_CDR_STOP		BIT(27)

#define VDE_LATCH		0x00010
#define VDE_RESET		0x00030
#define VDE_ENABLE		0x00040
#define VDE_LAYERS		0x00044
#define VDE_LAYER_GUI		BIT(8)
#define VDE_LAYER_SIZE(n)	(0x00050 + (n) * 4)
#define VDE_GUI_FORMAT		0x00624
#define VDE_GUI_ADDR		0x0063c
#define VDE_GUI_STRIDE		0x00640
#define VDE_BUS_STOP		0x10000
#define VDE_BUS_STOP_EN		0x10004
#define VDE_BUS_IDLE		0x1000c
#define VDE_PIPE		0x20004
#define VDE_PIPE_ON		0x14015000
#define VDE_PIPE_OFF		0x02000000
#define VDE_OUTPUT		0x30000
#define VDE_OUTPUT_VGA		BIT(0)
#define VDE_OUTPUT_HDMI		BIT(4)
#define VDE_ACTIVE		0x30010
#define VDE_TOTAL		0x30020
#define VDE_HSYNC		0x30024
#define VDE_VSYNC		0x30028
#define VDE_HSYNC2		0x3002c
#define VDE_VSYNC2		0x30030
#define VDE_HACTIVE		0x30034
#define VDE_VACTIVE		0x30038
#define VDE_POLARITY		0x3003c
#define VDE_TFT_SYNC_LOW	(BIT(8) | BIT(12))
#define VDE_HSYNC_LOW		(BIT(0) | BIT(16))
#define VDE_VSYNC_LOW		(BIT(4) | BIT(20))
#define VDE_VGA_ORDER		0x300a4
#define VDE_VGA_ORDER_RGB	0x102

#define PHY_PRE_PLL_DOWN	BIT(0)
#define PHY_POST_PLL_DOWN	BIT(0)
#define PHY_POST_PLL_REF_TMDS	BIT(1)
#define PHY_POST_PLL_DIV_EN	(BIT(2) | BIT(3))
#define PHY_LOCKED		BIT(0)

#define HDMI_AVICONF0		0x1019
#define HDMI_AVICONF1		0x101a
#define HDMI_AVICONF2		0x101b
#define HDMI_AVIVID		0x101c

struct reg_val {
	u32 reg, val;
};

/* The PHY's pixel PLL, from 24 MHz */
struct phy_pll {
	u8 fbdiv, a4, a5, a6;
};

#define PHY_PLL(_fb, _ta, _tb, _tc, _pa, _pb, _pc, _pd) \
	{ _fb, (_ta) << 4 | (_tb) << 2 | (_tc), (_pb) << 5 | (_pa), \
	  (_pc) << 5 | (_pd) }

static const struct phy_pll pll_65000 = PHY_PLL(65, 2, 1, 1, 1, 1, 3, 4);
static const struct phy_pll pll_74250 = PHY_PLL(99, 0, 3, 3, 1, 2, 3, 4);
static const struct phy_pll pll_106500 = PHY_PLL(71, 0, 2, 2, 1, 0, 3, 4);
static const struct phy_pll pll_108000 = PHY_PLL(36, 0, 1, 1, 1, 0, 2, 2);
static const struct phy_pll pll_148500 = PHY_PLL(99, 0, 2, 2, 1, 0, 3, 4);

/* CEA-861 modes have a vic; the VPLL is vpll_m * 12 MHz */
static const struct a1_mode {
	const char *name;
	u32 khz;
	u16 w, hfp, hsync, hbp;
	u16 h, vfp, vsync, vbp;
	u8 hpos, vpos, vic;
	u8 vpll_m, pixel_div;
	const struct phy_pll *pll;
} modes[] = {
	{ "720p60", 74250, 1280, 110, 40, 220, 720, 5, 5, 20, 1, 1, 4,
	  99, 16, &pll_74250 },
	{ "720p50", 74250, 1280, 440, 40, 220, 720, 5, 5, 20, 1, 1, 19,
	  99, 16, &pll_74250 },
	{ "1080p60", 148500, 1920, 88, 44, 148, 1080, 4, 5, 36, 1, 1, 16,
	  99, 8, &pll_148500 },
	{ "1080p50", 148500, 1920, 528, 44, 148, 1080, 4, 5, 36, 1, 1, 31,
	  99, 8, &pll_148500 },
	{ "1280x1024", 108000, 1280, 48, 112, 248, 1024, 1, 3, 38, 1, 1, 0,
	  99, 11, &pll_108000 },
	{ "1024x768", 65000, 1024, 24, 136, 160, 768, 3, 6, 29, 0, 0, 0,
	  65, 12, &pll_65000 },
	{ "1440x900", 106500, 1440, 80, 152, 232, 900, 3, 6, 25, 0, 1, 0,
	  71, 8, &pll_106500 },
};

static const struct a1_mode *cur;

const char *a1_disp_mode_name(int i)
{
	return i < ARRAY_SIZE(modes) ? modes[i].name : NULL;
}

static const struct a1_mode *mode_find(const char *name)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(modes); i++)
		if (!strcmp(name, modes[i].name))
			return &modes[i];
	return NULL;
}

int a1_disp_mode_size(const char *name, int *width, int *height)
{
	const struct a1_mode *m = mode_find(name);

	if (!m)
		return -EINVAL;
	*width = m->w;
	*height = m->h;
	return 0;
}

static void vde_write(u32 reg, u32 val)
{
	writel(val, VDE + reg);
}

static void vde_set(u32 reg, u32 bits)
{
	setbits_le32(VDE + reg, bits);
}

static void vde_table(const struct reg_val *t, int n)
{
	for (; n--; t++)
		vde_write(t->reg, t->val);
}

static int cdr_set(u32 reg, u32 flags, int div)
{
	u32 val;

	cpm_outl(CPM_CDR_VPLL | CPM_CDR_CE | flags | (div - 1), reg);
	return readl_poll_timeout(CPM + reg, val, !(val & CPM_CDR_BUSY),
				  10000);
}

static int clocks_start(const struct a1_mode *m)
{
	u32 pll = m->vpll_m << 20 | 1 << 14 | 2 << 11 | 1 << 8;
	int core_div = m->vpll_m == 99 ? 3 : 2;
	u32 val;

	cpm_outl(cpm_inl(CPM_CLKGR0) & ~(CPM_CLKGR_VDE | CPM_CLKGR_HDMI |
					 CPM_CLKGR_VGA), CPM_CLKGR0);
	cpm_outl(pll, CPM_CPVPCR);
	cpm_outl(pll | CPM_PLL_ENABLE, CPM_CPVPCR);
	if (readl_poll_timeout(CPM + CPM_CPVPCR, val,
			       val & CPM_PLL_STABLE, 10000) ||
	    cdr_set(CPM_VDEACDR, 0, 2) ||
	    cdr_set(CPM_VDEMCDR, 0, core_div) ||
	    cdr_set(CPM_VDEVCDR, CPM_HDMI_LINK_OFF, m->pixel_div)) {
		printf("bootlogo: the display clocks did not start\n");
		return -ETIMEDOUT;
	}
	return 0;
}

static void clocks_stop(void)
{
	static const u32 regs[] = { CPM_VDEVCDR, CPM_VDEMCDR, CPM_VDEACDR };
	int i;

	for (i = 0; i < ARRAY_SIZE(regs); i++) {
		cpm_outl(cpm_inl(regs[i]) | CPM_CDR_CE | CPM_CDR_STOP, regs[i]);
		udelay(10);
	}
	cpm_outl(cpm_inl(CPM_CLKGR0) | CPM_CLKGR_VDE | CPM_CLKGR_HDMI |
		 CPM_CLKGR_VGA, CPM_CLKGR0);
}

static void phy_write(u32 reg, u32 val)
{
	writel(val, PHY + reg * 4);
}

static void phy_mod(u32 reg, u32 clear, u32 set)
{
	clrsetbits_le32(PHY + reg * 4, clear, set);
}

static int phy_locked(u32 reg)
{
	u32 val;

	return readl_poll_timeout(PHY + reg * 4, val, val & PHY_LOCKED,
				  30000);
}

static void phy_stop(void)
{
	phy_mod(0xb2, 0xf, 0);
	phy_write(0xbe, 0);
	phy_mod(0xaa, 0, PHY_POST_PLL_DOWN);
	phy_write(0xb4, 0);
	phy_mod(0xa0, 0, PHY_PRE_PLL_DOWN);
}

static int phy_start(struct dw_hdmi *hdmi, uint hz)
{
	const struct phy_pll *pll = cur->pll;
	bool slow = hz <= 74250000;

	phy_mod(0xb0, 0, BIT(2));
	phy_write(0xcc, 0x0f);

	phy_mod(0xa0, BIT(1), PHY_PRE_PLL_DOWN);
	phy_write(0xa1, 1);
	phy_write(0xa2, 0x70);
	phy_write(0xa3, pll->fbdiv);
	phy_write(0xa5, pll->a5);
	phy_write(0xa6, pll->a6);
	phy_write(0xa4, pll->a4);
	phy_write(0xd3, 0);
	phy_write(0xd2, 0);
	phy_write(0xd1, 0);
	phy_mod(0xa0, PHY_PRE_PLL_DOWN, 0);
	if (phy_locked(0xa9))
		goto fail;

	phy_mod(0xaa, 0, PHY_POST_PLL_DOWN);
	phy_write(0xac, 40);
	phy_write(0xab, slow ? 1 : 2);
	phy_mod(0xad, 3, slow ? 3 : 1);
	phy_write(0xaa, PHY_POST_PLL_DIV_EN | PHY_POST_PLL_REF_TMDS |
		  PHY_POST_PLL_DOWN);
	phy_mod(0xaa, PHY_POST_PLL_DOWN, 0);
	if (phy_locked(0xaf))
		goto fail;

	phy_write(0xb4, 0x07);
	phy_write(0xbe, 0x70);
	phy_mod(0xb2, 0, 0xf);
	phy_mod(0x02, BIT(0), 0);
	mdelay(1);
	phy_mod(0x02, 0, BIT(0));

	cpm_outl(cpm_inl(CPM_VDEVCDR) & ~CPM_HDMI_LINK_OFF, CPM_VDEVCDR);
	return 0;

fail:
	printf("bootlogo: the HDMI PHY did not lock\n");
	phy_stop();
	return -ETIMEDOUT;
}

#define TE(v)	{ .min = (v), .typ = (v), .max = (v) }

static int hdmi_start(const struct a1_mode *m)
{
	struct dw_hdmi hdmi = {
		.ioaddr = HDMI_BASE,
		.reg_io_width = 4,
		.phy_set = phy_start,
		.hdmi_data = {
			.enc_in_bus_format = MEDIA_BUS_FMT_RGB888_1X24,
			.enc_out_bus_format = MEDIA_BUS_FMT_RGB888_1X24,
		},
	};
	const struct display_timing timing = {
		.pixelclock = TE(m->khz * 1000),
		.hactive = TE(m->w),
		.hfront_porch = TE(m->hfp),
		.hsync_len = TE(m->hsync),
		.hback_porch = TE(m->hbp),
		.vactive = TE(m->h),
		.vfront_porch = TE(m->vfp),
		.vsync_len = TE(m->vsync),
		.vback_porch = TE(m->vbp),
		.flags = (m->hpos ? DISPLAY_FLAGS_HSYNC_HIGH : 0) |
			 (m->vpos ? DISPLAY_FLAGS_VSYNC_HIGH : 0),
		.hdmi_monitor = !!m->vic,
	};
	int ret;

	dw_hdmi_init(&hdmi);
	ret = dw_hdmi_enable(&hdmi, &timing);
	if (ret)
		return ret;

	writel(0x40, HDMI + HDMI_AVICONF0 * 4);
	writel(0x28, HDMI + HDMI_AVICONF1 * 4);
	writel(0, HDMI + HDMI_AVICONF2 * 4);
	writel(m->vic, HDMI + HDMI_AVIVID * 4);
	return 0;
}

static void dac_start(void)
{
	static const u16 off[] = {
		0x58, 0x5c, 0x6c, 0x70, 0x80, 0x84, 0x00,
	};
	static const struct reg_val on[] = {
		{ 0x000, 0x1f }, { 0x020, 0x64 }, { 0x2b8, 0x04 },
		{ 0x2cc, 0x08 }, { 0x2c0, 0x80 }, { 0x288, 0x06 },
		{ 0x294, 0x06 }, { 0x2a0, 0x06 }, { 0x2c4, 0x24 },
		{ 0x2c8, 0x00 }, { 0x2d8, 0x00 }, { 0x2e0, 0x00 },
		{ 0x2e8, 0x00 },
	};
	int i;

	gpio_set_func(GPIO_PORT_C, GPIO_FUNC_0, 0xf << 2);
	writel(0x3 << 2, IO(GPIO_BASE + GPIO_PORT_C * 0x1000 + PXPDS1S));

	for (i = 0; i < ARRAY_SIZE(off); i++)
		writel(0, DAC + off[i]);
	mdelay(20);
	for (i = 0; i < ARRAY_SIZE(on); i++)
		writel(on[i].val, DAC + on[i].reg);
	mdelay(20);
}

static void dac_stop(void)
{
	clrbits_le32(DAC + 0x280, 0x08);
	clrbits_le32(DAC + 0x288, 0x04);
	clrbits_le32(DAC + 0x294, 0x04);
	clrbits_le32(DAC + 0x2a0, 0x04);
}

static void vde_stop(void)
{
	u32 val;

	clrbits_le32(VDE + VDE_ENABLE, BIT(0));
	vde_set(VDE_LATCH, BIT(0));
	vde_write(VDE_BUS_STOP_EN, 1);
	vde_set(VDE_BUS_STOP, BIT(0));
	if (readl_poll_timeout(VDE + VDE_BUS_IDLE, val, val == 1, 100000))
		printf("bootlogo: the display did not stop reading\n");
	vde_set(VDE_RESET, BIT(0));
	mdelay(10);
}

static void vde_start(const struct a1_mode *m, const u32 *frame)
{
	static const struct reg_val pipe[] = {
		{ 0x20200, 0x000003ff }, { 0x20204, 0x000003ff },
		{ 0x20208, 0x000003ff }, { 0x2020c, 0x000003ff },
		{ 0x20210, 0x000003ff }, { 0x20214, 0x000003ff },
		{ 0x20218, 0x04000400 }, { 0x2021c, 0x04000400 },
		{ 0x20220, 0x04000400 }, { 0x20224, 0x00000400 },
		{ 0x20228, 0x00000000 }, { 0x2022c, 0x00000400 },
		{ 0x20230, 0x00000000 }, { 0x20234, 0x00000400 },
		{ 0x20254, 0x00010000 }, { 0x20258, 0x00010400 },
		{ 0x2025c, 0x03ff0000 }, { 0x20260, 0x03ff0000 },
		{ 0x20264, 0x00000001 }, { 0x20268, 0x00210001 },
		{ 0x2026c, 0x00000000 }, { 0x20008, 0x00808000 },
		{ 0x20270, 0x00808000 },
		/* the GUI layer opaque, no colour key */
		{ 0x202c0, 0xffffff00 }, { 0x202c4, 0xffffffff },
		{ 0x202d0, 0x00000000 }, { 0x202d4, 0x00010000 },
		{ 0x202d8, 0x00ffff00 },
		{ VDE_PIPE, VDE_PIPE_ON },
	};
	u32 hstart = m->hsync + m->hbp + 1, vstart = m->vsync + m->vbp + 1;
	u32 htotal = m->w + m->hfp + m->hsync + m->hbp;
	u32 vtotal = m->h + m->vfp + m->vsync + m->vbp;
	u32 polarity = VDE_TFT_SYNC_LOW, size = m->h << 16 | m->w;
	int i;

	if (!m->hpos)
		polarity |= VDE_HSYNC_LOW;
	if (!m->vpos)
		polarity |= VDE_VSYNC_LOW;

	if (readl(VDE + VDE_ENABLE) & BIT(0))
		vde_stop();

	vde_write(VDE_ACTIVE, size);
	vde_write(VDE_TOTAL, vtotal << 16 | htotal);
	vde_write(VDE_HACTIVE, (hstart + m->w) << 16 | hstart);
	vde_write(VDE_VACTIVE, (vstart + m->h) << 16 | vstart);
	vde_write(VDE_HSYNC, (m->hsync + 1) << 16 | 1);
	vde_write(VDE_HSYNC2, (m->hsync + 1) << 16 | 1);
	vde_write(VDE_VSYNC, (m->vsync + 1) << 16 | 1);
	vde_write(VDE_VSYNC2, (m->vsync + 1) << 16 | 1);
	vde_write(VDE_POLARITY, polarity);
	for (i = 0; i < 4; i++)
		vde_write(VDE_LAYER_SIZE(i), size);
	vde_table(pipe, ARRAY_SIZE(pipe));

	vde_write(VDE_GUI_FORMAT, 0);
	vde_write(VDE_GUI_ADDR, CPHYSADDR(frame));
	vde_write(VDE_GUI_STRIDE, m->w * 4);
	vde_write(VDE_LAYERS, VDE_LAYER_GUI);
	vde_set(VDE_ENABLE, BIT(0));
	vde_set(VDE_LATCH, BIT(0));
}

int a1_disp_start(const char *mode, const u32 *frame)
{
	const struct a1_mode *m = mode_find(mode);
	int ret;

	if (!m)
		return -EINVAL;
	a1_disp_stop();

	flush_dcache_range((ulong)frame, (ulong)frame + m->w * m->h * 4);
	ret = clocks_start(m);
	if (ret) {
		clocks_stop();
		return ret;
	}
	cur = m;
	vde_start(m, frame);

	vde_write(VDE_VGA_ORDER, VDE_VGA_ORDER_RGB);
	dac_start();
	vde_set(VDE_OUTPUT, VDE_OUTPUT_VGA);

	/* VGA stays on without HDMI */
	if (!hdmi_start(m))
		vde_set(VDE_OUTPUT, VDE_OUTPUT_HDMI);
	return 0;
}

void a1_disp_stop(void)
{
	if (!cur)
		return;
	clrbits_le32(VDE + VDE_OUTPUT, VDE_OUTPUT_VGA | VDE_OUTPUT_HDMI);
	dac_stop();
	phy_stop();
	vde_write(VDE_PIPE, VDE_PIPE_OFF);
	vde_write(VDE_LAYERS, 0);
	vde_stop();
	clocks_stop();
	cur = NULL;
}

void arch_preboot_os(void)
{
	a1_disp_stop();
}

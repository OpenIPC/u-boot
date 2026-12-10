// SPDX-License-Identifier: GPL-2.0+
/*
 * Novatek NA51068 (NT98321, NT98323) display for a boot logo: LCD310 (the
 * SDK's "LCD300") at one output mode, its first plane showing one 32-bit
 * RGB picture, out on the VGA DAC and the HDMI transmitter.
 *
 * The LCD310, clock, reset and VGA DAC set-up is the vendor's, from the
 * NT9832x SDK v1.02.024's U-Boot 2016.07 common/cmd_bootlogo.c ("bootlogo
 * [hdmi]", GPL-2.0+): its PMU table, display PLL and divider, plane,
 * scalers, colour conversions, mixer and timing writes, in its order, with
 * its values. Changed: the mode table is OpenIPC's (the vendor had 720p,
 * 1080p and 1024x768 at fixed 1024x768 ARGB1555 input), the plane is 32-bit
 * RGB at the screen's size (no scaling), the display PLL is brought back to
 * 297 MHz when a mode divides it (the vendor only ever moved it away), and
 * the outputs can be turned off. HDMI is nvt_hdmi.c, OpenIPC's own.
 *
 * Nothing here waits on the hardware, apart from HDMI's bounded wait for
 * its pixel clock: a missing monitor only means nobody sees the picture.
 */
#include <common.h>
#include <asm/io.h>
#include <linux/delay.h>
#include <asm/arch/na51068.h>
#include <nvt_disp.h>

#define LCD_BASE	0xFDA00000	/* LCD310, the SDK's CONFIG_LCDC300_BASE */
#define TVE_BASE	0xFAD00000	/* TVE100 and the DACs */
#define MAU_BASE	0xFC400000	/* the DDR arbiter */

/* LCD310 */
#define FUNC_CTRL	0x000
#define  FUNC_UPDATE	BIT(31)
#define BG_PARM0	0x004		/* background size */
#define BG_PARM1	0x008		/* its Y */
#define BG_PARM2	0x00C		/* its Cb, Cr */
#define CH0_ADDR	0x010
#define CH0_SIZE	0x018		/* +0x08..0x24 from CH0_ADDR */
#define CH0_Y_XY	0x01C
#define CH0_CBR_XY	0x020
#define CH0_Y_OFS	0x024
#define CH0_CBR_OFS	0x028
#define CH0_SC_SIZE	0x02C
#define CH0_ALPHA	0x030
#define CH0_CTRL	0x034
#define  CH_EN		BIT(31)
#define  CH_FMT_RGB888	2		/* 32 bits a pixel */
#define CSC_RGB2YUV	0x0B0		/* ten registers */
#define PRELOAD0	0x170
#define PRELOAD1	0x174
#define MIXER0		0x190
#define MIXER1		0x194
#define INTR_MASK	0x1A8
#define INTR_CLR	0x1AC
#define CBAR_CTRL	0x1D0
#define CH0_XY		0x1E4
#define SDI_BYPASS	0x400
#define SDI_ALG0	0x404
#define SDI_SRC_DIM	0x40C
#define SDI_DST_DIM	0x410
#define SDI_STEP	0x414
#define SDI_DIV		0x418
#define SDI_AVG_MSK	0x41C
#define SDI_CROP0	0x45C
#define SDO_BYPASS	0x500
#define SDO_ALG		0x504
#define SDO_SRC_DIM	0x508
#define SDO_DST_DIM	0x50C
#define SDO_STEP	0x510
#define SDO_DIV		0x514
#define SDO_AVG_MSK	0x518
#define D1_WRITE_BACK	0x52C
#define VTC_CTRL	0x800
#define  VTC_EN		BIT(0)
#define VTC_HTIMING1	0x804		/* back porch << 16 | front porch */
#define VTC_HTIMING2	0x808		/* sync << 16 | active */
#define VTC_VTIMING3	0x80C
#define VTC_VTIMING4	0x810
#define VTC_YUV2RGB	0x814		/* nine registers, then the clipping */
#define VTC_YUV2RGB_EN	0x838
#define VTC_TV_SIZE	0x840
#define VTC_TV_ACTIVE	0x844
#define VTC_TV_VBLK	0x848
#define VTC_TV_HBLK	0x84C
#define VTC_FRAME_RST	0x854

/* CG ("PMU" in the vendor's code) */
#define CG(off)		(NVT_CG_BASE + (off))
#define CG_DISP0_PLL	0x10620		/* PLL9's ratio, a byte at +0, 4, 8 */
#define CG_LCD_CLK	0x174		/* [23:18] divider - 1, [17:16] PLL */
#define CG_APB_RSTN	0x58		/* 1: out of reset; 8 LCD310, 30 HDMI */
#define CG_APB_GATE	0x70		/* 1: gated; 8 LCD310, 6 HDMI */
#define DISP_PLL_KHZ	297000

/* TVE100 */
#define TVE_DAC_SRC	0x68		/* [1:0] 1: LCD310 RGB 0 */
#define TVE_VGA_PD	0x58
#define TVE_VGA_R	0x5C
#define VGA_MAX_KHZ	200000

struct nvt_mode {
	const char *name;
	u16 w, h;
	u32 pclk;			/* kHz */
	u16 hsync, hbp, hfp;
	u8 vsync, vbp, vfp;
	u8 vic, aspect;			/* HDMI AVI InfoFrame; 0 is VESA */
};

/* CEA-861 and VESA DMT timings */
static const struct nvt_mode modes[] = {
	{ "720p60",    1280,  720,  74250,  40, 220, 110, 5, 20, 5, 4,  2 },
	{ "720p50",    1280,  720,  74250,  40, 220, 440, 5, 20, 5, 19, 2 },
	{ "1080p60",   1920, 1080, 148500,  44, 148,  88, 5, 36, 4, 16, 2 },
	{ "1080p50",   1920, 1080, 148500,  44, 148, 528, 5, 36, 4, 31, 2 },
	{ "1280x1024", 1280, 1024, 108000, 112, 248,  48, 3, 38, 1, 0,  0 },
	{ "1024x768",  1024,  768,  65000, 136, 160,  24, 6, 29, 3, 0,  0 },
	{ "1440x900",  1440,  900, 106500, 152, 232,  80, 6, 25, 3, 0,  0 },
};

static const struct nvt_mode *cur;

/* the vendor's pmu_reg_tbl, the entries it writes: offset, value, mask */
static const u32 pmu_tbl[][3] = {
	{ 0x50, BIT(6) | BIT(2), BIT(6) | BIT(2) },	/* ARESETN release */
	{ 0x54, BIT(13), BIT(13) },
	{ 0x58, BIT(30) | BIT(8) | BIT(4), BIT(30) | BIT(8) | BIT(4) },
	{ 0x60, 0, (3 << 14) | BIT(11) },		/* AClkOff: ungate */
	{ 0x68, 0, BIT(13) },
	{ 0x6C, 0, BIT(2) },				/* hdmi0m */
	{ 0x70, 0, (7 << 6) | BIT(4) },			/* PClk0Off */
	{ 0x80, 0x11, 0xFF },
	{ 0x30080, 0x11111, 0xFFFFF },			/* HDMI pinmux (TOP) */
};

/* BT.601 RGB to YUV for the plane, YUV to RGB for the output (the vendor's) */
static const s16 rgb2yuv[] = { 0, 0, 0, 256, 2048, 2048,
			       1032, 201, 526, -596, 899, -303, -754, -145, 899 };
static const s16 yuv2rgb[] = { -256, -2048, -2048, 0, 0, 0,
			       2384, -803, -1665, 2384, 4131, 0, 2384, 0, 3269 };

static void lcd_w(u32 off, u32 val)
{
	writel(val, LCD_BASE + off);
}

static u32 pair(int hi, int lo)
{
	return (u32)(hi & 0xFFFF) << 16 | (lo & 0xFFFF);
}

const char *nvt_disp_mode_name(int i)
{
	return i < ARRAY_SIZE(modes) ? modes[i].name : NULL;
}

static const struct nvt_mode *mode_find(const char *name)
{
	int m;

	for (m = 0; m < ARRAY_SIZE(modes); m++)
		if (!strcmp(name, modes[m].name))
			return &modes[m];
	return NULL;
}

int nvt_disp_mode_size(const char *name, int *width, int *height)
{
	const struct nvt_mode *m = mode_find(name);

	if (!m)
		return -EINVAL;
	*width = m->w;
	*height = m->h;
	return 0;
}

static u32 disp_pll_khz(void)
{
	u32 ratio = readl(CG(CG_DISP0_PLL)) & 0xFF;

	ratio |= (readl(CG(CG_DISP0_PLL + 4)) & 0xFF) << 8;
	ratio |= (readl(CG(CG_DISP0_PLL + 8)) & 0xFF) << 16;
	/* ratio * 12000 / 2^17 kHz, within 32 bits */
	return (ratio >> 5) * 375 / 128;
}

/* PLL9 = ratio * 12 MHz / 2^17, the ratio from the rate in 100 kHz */
static void disp_pll_set(u32 khz)
{
	u32 ratio = (khz / 100) * 131072 / 120;

	if (disp_pll_khz() == khz)
		return;
	writel(ratio & 0xFF, CG(CG_DISP0_PLL));
	writel((ratio >> 8) & 0xFF, CG(CG_DISP0_PLL + 4));
	writel((ratio >> 16) & 0xFF, CG(CG_DISP0_PLL + 8));
	udelay(100);
}

/* lcd300_pinmux_init(), platform_pmu_calculate_clk() */
static void lcd_clocks(const struct nvt_mode *m)
{
	u32 pll, div, i, vga_off;

	for (i = 0; i < ARRAY_SIZE(pmu_tbl); i++)
		clrsetbits_le32(CG(pmu_tbl[i][0]), pmu_tbl[i][2], pmu_tbl[i][1]);
	clrsetbits_le32(TVE_BASE + TVE_DAC_SRC, 3, 1);

	/* 297 MHz when the mode divides it, else PLL9 at the pixel clock */
	disp_pll_set(DISP_PLL_KHZ % m->pclk ? m->pclk : DISP_PLL_KHZ);
	pll = disp_pll_khz();
	div = (pll + m->pclk / 2) / m->pclk - 1;
	clrsetbits_le32(CG(CG_LCD_CLK), (0x3F << 18) | (3 << 16),
			(div & 0x3F) << 18);

	/* the VGA DAC off past 200 MHz, as the vendor */
	vga_off = m->pclk >= VGA_MAX_KHZ;
	writel(vga_off, TVE_BASE + TVE_VGA_PD);
	for (i = 0; i < 3; i++)
		writel(0x120 | vga_off, TVE_BASE + TVE_VGA_R + 4 * i);
}

static void lcd_csc(u32 off, const s16 *c)
{
	lcd_w(off + 0x00, pair(c[1], c[0]));
	lcd_w(off + 0x04, pair(0, c[2]));
	lcd_w(off + 0x08, pair(c[4], c[3]));
	lcd_w(off + 0x0C, pair(0, c[5]));
	lcd_w(off + 0x10, pair(c[7], c[6]));
	lcd_w(off + 0x14, pair(c[9], c[8]));
	lcd_w(off + 0x18, pair(c[11], c[10]));
	lcd_w(off + 0x1C, pair(c[13], c[12]));
	lcd_w(off + 0x20, pair(0, c[14]));
}

/* lcd300_control_en() */
static void lcd_enable(bool on)
{
	lcd_w(INTR_MASK, 0);
	lcd_w(INTR_CLR, 0xFF);
	clrsetbits_le32(LCD_BASE + VTC_CTRL, VTC_EN, on ? VTC_EN : 0);
}

/* lcd300_init(): the screen-sized plane 0, no scaling, then the timing */
static void lcd_start(const struct nvt_mode *m, phys_addr_t fb)
{
	u32 w = m->w, h = m->h, size = pair(h, w);
	u32 htotal = w + m->hsync + m->hbp + m->hfp;
	u32 vblank = m->vsync + m->vbp + m->vfp;
	u32 vblk0 = m->vic ? m->vsync + m->vbp : vblank;
	u32 vblk2 = m->vic ? m->vfp : 0;

	lcd_enable(false);
	lcd_w(CH0_ADDR, fb);
	setbits_le32(LCD_BASE + FUNC_CTRL, FUNC_UPDATE);
	lcd_w(BG_PARM0, size);			/* black: Y 0, Cb Cr 2048 */
	lcd_w(BG_PARM1, 0);
	lcd_w(BG_PARM2, pair(2048, 2048));
	lcd_w(CBAR_CTRL, 0);			/* no colour bars */

	/* dev_channel_cfg(): reload 4 x 1, 32-beat bursts */
	lcd_w(CH0_SIZE, size);
	lcd_w(CH0_Y_XY, 0);
	lcd_w(CH0_CBR_XY, 0);
	lcd_w(CH0_Y_OFS, 0);
	lcd_w(CH0_CBR_OFS, 0);
	lcd_w(CH0_SC_SIZE, size);
	lcd_w(CH0_ALPHA, 0xFF00FF00);		/* alpha1 255, global 255 */
	lcd_w(CH0_CTRL, CH_EN | 4 << 20 | 1 << 18 | 32 << 4 | CH_FMT_RGB888);
	lcd_w(PRELOAD0, pair(0, 511));
	lcd_w(PRELOAD1, pair(512, 1023));
	lcd_csc(CSC_RGB2YUV, rgb2yuv);
	clrbits_le32(LCD_BASE + CSC_RGB2YUV + 0x24, 7);	/* no clipping */
	lcd_w(CH0_XY, 0);

	/* dev_input_scaler(): bypassed, 1:1 */
	lcd_w(SDI_ALG0, 0);
	lcd_w(SDI_ALG0 + 4, 0);
	lcd_w(SDI_BYPASS, 3);
	lcd_w(SDI_SRC_DIM, size);
	lcd_w(SDI_DST_DIM, size);
	lcd_w(SDI_STEP, pair(1024, 1024));
	lcd_w(SDI_DIV, pair(4096, 4096));
	lcd_w(SDI_AVG_MSK, 768 << 16 | 2 << 8 | 8);
	lcd_w(SDI_CROP0, pair(w, 0));
	lcd_w(SDI_CROP0 + 4, pair(h, 0));

	lcd_csc(VTC_YUV2RGB, yuv2rgb);
	lcd_w(VTC_YUV2RGB_EN, 1);		/* input clipping */

	/* dev_output_scaler0(): output 0 on, bypassed */
	lcd_w(D1_WRITE_BACK, 0);
	lcd_w(D1_WRITE_BACK + 4, 0);
	lcd_w(D1_WRITE_BACK + 8, 0);
	lcd_w(SDO_ALG, 0);
	lcd_w(SDO_SRC_DIM, size);
	lcd_w(SDO_BYPASS, 1 << 8 | 3);
	lcd_w(SDO_DST_DIM, size);
	lcd_w(SDO_STEP, pair(1024, 1024));
	lcd_w(SDO_DIV, pair(4096, 4096));
	lcd_w(SDO_AVG_MSK, 768 << 16 | 2 << 8 | 8);

	/* dev_load_mixer(): layer n is plane n */
	lcd_w(MIXER0, 0xE4);
	lcd_w(MIXER1, 0);
	lcd_w(MIXER1 + 4, 0);

	/*
	 * translate_timing(): the LCD (RGB, VGA, HDMI) timing, and the
	 * BT.1120 one, which shares the generator; HDTV mode
	 */
	lcd_w(VTC_HTIMING1, pair(m->hbp, m->hfp));
	lcd_w(VTC_HTIMING2, pair(m->hsync, w));
	lcd_w(VTC_VTIMING3, pair(m->vbp, m->vfp));
	lcd_w(VTC_VTIMING4, pair(m->vsync, h));
	lcd_w(VTC_FRAME_RST, 0);
	lcd_w(VTC_TV_SIZE, pair(h + vblank, htotal));
	lcd_w(VTC_TV_ACTIVE, size);
	lcd_w(VTC_TV_VBLK, pair(vblk2, vblk0));
	lcd_w(VTC_TV_HBLK, htotal - w - 8);	/* less SAV and EAV */
	lcd_w(VTC_CTRL, BIT(19) | BIT(16) | BIT(7) | BIT(1));
	lcd_enable(true);
}

int nvt_disp_start(const char *name, int *width, int *height)
{
	const struct nvt_mode *m = mode_find(name);

	if (!m)
		return -EINVAL;
	nvt_disp_stop();
	/* dev_mau_priority(): the display's DDR priority low (2) */
	clrsetbits_le32(MAU_BASE + 4, 3 << 2, 2 << 2);
	lcd_clocks(m);
	cur = m;
	*width = m->w;
	*height = m->h;
	return 0;
}

int nvt_disp_show(phys_addr_t rgb, int width, int height)
{
	if (!cur)
		return -EINVAL;
	if (width != cur->w || height != cur->h)
		return -ERANGE;
	lcd_start(cur, rgb);
	/* VGA runs without it: a failed HDMI start is not fatal */
	if (nvt_hdmi_start(cur->pclk, cur->vic, cur->aspect))
		printf("bootlogo: HDMI did not start, VGA only\n");
	return 0;
}

/*
 * LCD310 and the HDMI transmitter answer only with their APB reset
 * released and clock ungated: a block a loader never woke stays alone.
 */
static bool cg_awake(u32 rstn_bit, u32 gate_bit)
{
	return (readl(CG(CG_APB_RSTN)) & rstn_bit) &&
	       !(readl(CG(CG_APB_GATE)) & gate_bit);
}

void nvt_disp_stop(void)
{
	/*
	 * Whatever left them on (this U-Boot's bootlogo, or something
	 * before it), not only what bootlogo started
	 */
	if (cg_awake(BIT(30), BIT(6)))
		nvt_hdmi_stop();
	if (cg_awake(BIT(8), BIT(8)) &&
	    (cur || (readl(LCD_BASE + VTC_CTRL) & VTC_EN))) {
		lcd_enable(false);
		clrbits_le32(LCD_BASE + CH0_CTRL, CH_EN);
		setbits_le32(LCD_BASE + FUNC_CTRL, FUNC_UPDATE);
	}
	cur = NULL;
}

bool nvt_disp_active(void)
{
	return cur != NULL;
}

/*
 * The picture's buffer: the 8 MiB below U-Boot's link address
 * (/nvt_memory_cfg/uboot). On NT98323 that is 0x1D800000, past ${osmem}
 * (Linux's mem=) in the vendor media modules' pool. On NT98321, with
 * U-Boot at 0x06000000 where the boards' own loaders put it, it is
 * 0x05800000, and board_lmb_reserve() keeps bootm off it while it is
 * shown. The display is off before Linux starts (board_quiesce_devices()).
 */
phys_addr_t nvt_disp_buf(void)
{
	return NVT_UBOOT_BASE - NVT_DISP_BUF_SIZE;
}

/*
 * Before Linux: the vendor's display modules set the outputs up from
 * scratch, and a frame read from memory the kernel hands out would show
 * whatever lands there.
 */
void board_quiesce_devices(void)
{
	nvt_disp_stop();
}

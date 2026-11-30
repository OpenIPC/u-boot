// SPDX-License-Identifier: GPL-2.0+
/*
 * HiSilicon NVR display for a boot logo: the VO device that drives HDMI and
 * VGA started at one output mode with the vendor's VO driver (the SoC's
 * vou.c, from its U-Boot 2010.06 startvo/startgx/startvl commands), the
 * HDMI transmitter with the vendor's hdmi_v2 boot path, and one picture on
 * the graphics layer (the drawn logo, ARGB8888) or the video layer (a
 * JPEG, YUV 4:2:0).
 *
 *   SoC          device       graphics layer    video layer
 *   Hi3536DV100  DHD (dev 0)  G4 (Linux fb0)    VHD1
 *   Hi3536CV100  DHD0         G0 (Linux fb0)    VHD0
 *   Hi3520D      DHD0         G0 (Linux fb0)    -   (Hi3520DV100/DV200,
 *                                                    Hi3515AV100)
 *
 * The Hi3520D shows it on VGA only: its vendor HDMI driver is Silicon
 * Image's code, which may not be distributed, so it is not here.
 *
 * Nothing here waits on the hardware without a bound: the VO driver only
 * writes registers (its one wait is a fixed 25 ms for the last frame after
 * the device is turned off), and the HDMI boot path reads no EDID and
 * waits on DDC with the vendor's millisecond bounds, so a missing monitor
 * only means nobody sees the picture.
 */
#include <common.h>
#include <asm/global_data.h>
#include <linux/delay.h>
#include <hi_disp.h>

DECLARE_GLOBAL_DATA_PTR;

#if defined(CONFIG_TARGET_HI3536DV100)
#include "hi3536dv100/hi3536dv100_vo.h"
#define HI_VO_DEV	VOU_DEV_DHD1
#define HI_VO_VIDEO	1	/* the vendor's vou.c has startvl */
#define HI_VO_HDMI	1
#elif defined(CONFIG_TARGET_HI3536CV100)
#include "hi3536c/hi3536c_vo.h"
#define HI_VO_DEV	VOU_DEV_DHD0
#define HI_VO_VIDEO	1
#define HI_VO_HDMI	1
#elif defined(CONFIG_TARGET_HI3520DV100_FAMILY)
#include "hi3520d/hi3520d_vo.h"
#define HI_VO_DEV	VOU_DEV_DHD0
#define HI_VO_VIDEO	0	/* graphics only */
#define HI_VO_HDMI	0	/* VGA only: see below */
#endif

/* the vendor's vou.c and boot_hdmi_intf.c */
int set_vobg(unsigned int dev, unsigned int rgb);
int start_vo(unsigned int dev, unsigned int type, unsigned int sync);
int stop_vo(unsigned int dev);
int start_gx(unsigned int layer, unsigned int addr, unsigned int strd,
	     unsigned int x, unsigned int y, unsigned int w, unsigned int h);
int stop_gx(unsigned int layer);
int start_videolayer(unsigned int layer, unsigned int addr,
		     unsigned int caddr, unsigned int strd, unsigned int x,
		     unsigned int y, unsigned int w, unsigned int h);
int stop_videolayer(unsigned int layer);
int hdmi_display(unsigned int vosync, unsigned int input, unsigned int output);
void hdmi_stop(void);

/* HI_HDMI_VIDEO_MODE_YCBCR444, in and out, as the vendor's startvo */
#define HDMI_YCBCR444	2

static const struct hi_disp_mode {
	const char *name;
	u16 width, height;
	u8 sync;
} modes[] = {
	{ "720p60",	1280,	720,	VO_OUTPUT_720P60 },
	{ "720p50",	1280,	720,	VO_OUTPUT_720P50 },
	{ "1080p60",	1920,	1080,	VO_OUTPUT_1080P60 },
	{ "1080p50",	1920,	1080,	VO_OUTPUT_1080P50 },
	{ "1280x1024",	1280,	1024,	VO_OUTPUT_1280x1024_60 },
	{ "1024x768",	1024,	768,	VO_OUTPUT_1024x768_60 },
	{ "1440x900",	1440,	900,	VO_OUTPUT_1440x900_60 },
};

static int cur_w, cur_h;
static bool gfx_on, video_on;
/* the bytes the shown picture's layer reads */
static phys_addr_t shown;
static ulong shown_len;
/* the last picture shown, for hi_disp_unhide() */
static struct {
	bool video;
	phys_addr_t addr;
	int w, h, stride;
} last;

const char *hi_disp_mode_name(int i)
{
	return i < ARRAY_SIZE(modes) ? modes[i].name : NULL;
}

static const struct hi_disp_mode *mode_find(const char *mode)
{
	int m;

	for (m = 0; m < ARRAY_SIZE(modes); m++)
		if (!strcmp(mode, modes[m].name))
			return &modes[m];
	return NULL;
}

int hi_disp_mode_size(const char *mode, int *width, int *height)
{
	const struct hi_disp_mode *m = mode_find(mode);

	if (!m)
		return -EINVAL;
	*width = m->width;
	*height = m->height;
	return 0;
}

int hi_disp_start(const char *mode, int *width, int *height)
{
	const struct hi_disp_mode *m = mode_find(mode);

	if (!m)
		return -EINVAL;
	hi_disp_stop();
	set_vobg(HI_VO_DEV, 0x000000);		/* black around a small picture */
	if (start_vo(HI_VO_DEV, HI_VO_HDMI ? VO_INTF_VGA | VO_INTF_HDMI :
		     VO_INTF_VGA, m->sync))
		return -EIO;
	cur_w = m->width;
	cur_h = m->height;
	/* VGA runs without it: a failed HDMI start is not fatal */
	if (HI_VO_HDMI &&
	    hdmi_display(m->sync, HDMI_YCBCR444, HDMI_YCBCR444))
		printf("bootlogo: HDMI did not start, VGA only\n");
	*width = cur_w;
	*height = cur_h;
	return 0;
}

/* whether a w x h picture can be shown at sw x sh */
static int fits(int sw, int sh, int w, int h)
{
	if (w < 16 || h < 16 || (w & 1) || (h & 1))
		return -EINVAL;
	if (w > sw || h > sh)
		return -ERANGE;
	return 0;
}

int hi_disp_fits(const char *mode, int w, int h)
{
	int sw, sh;

	return hi_disp_mode_size(mode, &sw, &sh) ?: fits(sw, sh, w, h);
}

/* the picture's place on the screen, centred, even as the layers need */
static int place(int w, int h, int *x, int *y)
{
	int ret = cur_w ? fits(cur_w, cur_h, w, h) : -EINVAL;

	if (ret)
		return ret;
	*x = (cur_w - w) / 2 & ~1;
	*y = (cur_h - h) / 2 & ~1;
	return 0;
}

int hi_disp_show_argb(phys_addr_t argb, int w, int h)
{
	int x, y, ret = place(w, h, &x, &y);

	if (ret)
		return ret;
	if (HI_VO_VIDEO && video_on)
		stop_videolayer(0);
	video_on = false;
	start_gx(0, argb, w * 4, x, y, w, h);
	gfx_on = true;
	shown = argb;
	shown_len = (ulong)w * h * 4;
	last.video = false;
	last.addr = argb;
	last.w = w;
	last.h = h;
	return 0;
}

int hi_disp_show_yuv(phys_addr_t luma, int w, int h, int stride)
{
	int x, y, ret = place(w & ~1, h & ~1, &x, &y);

	if (!HI_VO_VIDEO)
		return -ENOSYS;

	if (ret)
		return ret;
	if (gfx_on)
		stop_gx(0);
	gfx_on = false;
	if (HI_VO_VIDEO)
		/* chroma where the decoder put it: after the luma of the
		 * whole height rounded up to 16, not of the even height shown */
		start_videolayer(0, luma, luma + stride * ALIGN(h, 16), stride,
				 x, y, w & ~1, h & ~1);
	video_on = true;
	shown = luma;
	shown_len = (ulong)stride * ALIGN(h, 16) * 3 / 2;
	last.video = true;
	last.addr = luma;
	last.w = w;
	last.h = h;
	last.stride = stride;
	return 0;
}

bool hi_disp_shows(phys_addr_t addr, ulong len)
{
	return (gfx_on || video_on) && addr < shown + shown_len &&
	       shown < addr + len;
}

void hi_disp_hide(void)
{
	if (!gfx_on && !video_on)
		return;
	if (gfx_on)
		stop_gx(0);
	if (HI_VO_VIDEO && video_on)
		stop_videolayer(0);
	gfx_on = video_on = false;
	shown_len = 0;
	/* the layer stops at the next frame: wait for it (24 Hz and up) */
	mdelay(50);
}

int hi_disp_unhide(void)
{
	if (!cur_w || !last.w)
		return -ENODEV;
	return last.video ?
		hi_disp_show_yuv(last.addr, last.w, last.h, last.stride) :
		hi_disp_show_argb(last.addr, last.w, last.h);
}

int hi_disp_size(int *width, int *height)
{
	if (!cur_w)
		return -ENODEV;
	*width = cur_w;
	*height = cur_h;
	return 0;
}

void hi_disp_stop(void)
{
	if (!cur_w)
		return;
	hi_disp_hide();
	if (HI_VO_HDMI)
		hdmi_stop();
	stop_vo(HI_VO_DEV);
	cur_w = cur_h = 0;
	last.w = 0;
}

/*
 * The picture's buffer: the top HI_DISP_BUF_SIZE of DRAM, which U-Boot
 * relocates itself below (board_get_usable_ram_top). OpenIPC's kernel gets
 * mem=${osmem} from the bottom and the media heap (MMZ) is the rest, so the
 * buffer is the last of the MMZ that the heap's best-fit allocator hands
 * out; and the display is off before Linux starts (board_quiesce_devices).
 */
phys_addr_t hi_disp_buf(void)
{
	return gd->bd->bi_dram[0].start + gd->bd->bi_dram[0].size -
	       HI_DISP_BUF_SIZE;
}

ulong board_get_usable_ram_top(ulong total_size)
{
	return gd->ram_top - HI_DISP_BUF_SIZE;
}

/*
 * Before Linux: the vendor's MPP (open_vou) skips programming the output
 * mode when it finds the device already enabled ("Vo device has enabled in
 * uboot"), so an application asking for another mode than the logo's
 * would get the logo's timing. Turned off, the device is the application's
 * to set up from scratch.
 */
void board_quiesce_devices(void)
{
	hi_disp_stop();
}

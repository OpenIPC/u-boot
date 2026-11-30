// SPDX-License-Identifier: GPL-2.0+
/*
 * Rockchip NVR display for a boot logo (RK3588, RK3568): the VOP2 and the
 * board's HDMI output, both driver model devices (rk3588_vop.c,
 * rk3568_vop.c, rk3588_hdmi_qp.c, rk3568_hdmi.c), at a fixed mode.
 *
 * The mode is bootlogo's ($dispmode, 720p60 by default), not the
 * monitor's: no EDID is read, as on the HiSilicon NVRs, so a monitor that
 * cannot be read still gets the picture and the mode is the one the user
 * chose. The VOP2 asks rk_disp_get_timing() for it when it probes; a
 * mode change removes the video and display devices and probes them
 * again. Nothing probes them before bootlogo does (SYS_CONSOLE_IS_IN_ENV),
 * and they are removed before Linux starts (VIDEO_REMOVE): the window
 * off, the RK3588's HDMI PHY off.
 */
#include <display.h>
#include <dm.h>
#include <rk_disp.h>
#include <video.h>
#include <dm/device-internal.h>
#include <dm/uclass-internal.h>

/* CEA-861 (HDMI, vic) and VESA DMT/CVT (DVI) timings */
static const struct rk_disp_mode {
	const char *name;
	u32 clock;
	u16 w, hfp, hsync, hbp;
	u16 h, vfp, vsync, vbp;
	u8 hpos, vpos, vic;
} modes[] = {
	{ "720p60",	74250000, 1280, 110, 40, 220, 720, 5, 5, 20, 1, 1, 4 },
	{ "720p50",	74250000, 1280, 440, 40, 220, 720, 5, 5, 20, 1, 1, 19 },
	{ "1080p60",	148500000, 1920, 88, 44, 148, 1080, 4, 5, 36, 1, 1, 16 },
	{ "1080p50",	148500000, 1920, 528, 44, 148, 1080, 4, 5, 36, 1, 1, 31 },
	{ "1280x1024",	108000000, 1280, 48, 112, 248, 1024, 1, 3, 38, 1, 1, 0 },
	{ "1024x768",	65000000, 1024, 24, 136, 160, 768, 3, 6, 29, 0, 0, 0 },
	{ "1440x900",	106500000, 1440, 80, 152, 232, 900, 3, 6, 25, 0, 1, 0 },
};

/* the mode the next probe of the VOP2 takes, and the one it runs at */
static const struct rk_disp_mode *want, *running;

const char *rk_disp_mode_name(int i)
{
	return i < ARRAY_SIZE(modes) ? modes[i].name : NULL;
}

static const struct rk_disp_mode *mode_find(const char *mode)
{
	int m;

	for (m = 0; m < ARRAY_SIZE(modes); m++)
		if (!strcmp(mode, modes[m].name))
			return &modes[m];
	return NULL;
}

int rk_disp_mode_size(const char *mode, int *width, int *height)
{
	const struct rk_disp_mode *m = mode_find(mode);

	if (!m)
		return -EINVAL;
	*width = m->w;
	*height = m->h;
	return 0;
}

#define TE(v)	{ .min = (v), .typ = (v), .max = (v) }

int rk_disp_get_timing(struct display_timing *t)
{
	const struct rk_disp_mode *m = want;

	if (!m)
		return -ENOENT;
	*t = (struct display_timing){
		.pixelclock = TE(m->clock),
		.hactive = TE(m->w),
		.hfront_porch = TE(m->hfp),
		.hsync_len = TE(m->hsync),
		.hback_porch = TE(m->hbp),
		.vactive = TE(m->h),
		.vfront_porch = TE(m->vfp),
		.vsync_len = TE(m->vsync),
		.vback_porch = TE(m->vbp),
		.flags = (m->hpos ? DISPLAY_FLAGS_HSYNC_HIGH :
				    DISPLAY_FLAGS_HSYNC_LOW) |
			 (m->vpos ? DISPLAY_FLAGS_VSYNC_HIGH :
				    DISPLAY_FLAGS_VSYNC_LOW) |
			 DISPLAY_FLAGS_DE_HIGH,
		/* HDMI, with an AVI InfoFrame, for a CEA mode; DVI else */
		.hdmi_monitor = m->vic != 0,
	};
	return 0;
}

static void remove_active(enum uclass_id id)
{
	struct udevice *dev;

	for (uclass_find_first_device(id, &dev); dev;
	     uclass_find_next_device(&dev))
		if (device_active(dev))
			device_remove(dev, DM_REMOVE_NORMAL);
}

void rk_disp_stop(void)
{
	/* the VOP2 first: its window stops reading before the HDMI goes */
	remove_active(UCLASS_VIDEO);
	remove_active(UCLASS_DISPLAY);
	running = NULL;
}

int rk_disp_start(const char *mode, struct udevice **devp)
{
	const struct rk_disp_mode *m = mode_find(mode);
	struct udevice *dev;
	int ret;

	if (!m)
		return -EINVAL;
	ret = uclass_find_first_device(UCLASS_VIDEO, &dev);
	if (ret || !dev) {
		printf("bootlogo: no display controller\n");
		return -ENODEV;
	}
	if (device_active(dev) && running != m)
		rk_disp_stop();

	want = m;
	ret = device_probe(dev);
	if (ret) {
		printf("bootlogo: %s did not start at %s: %d\n", dev->name,
		       m->name, ret);
		/* a display it started stays in use: free it for a retry */
		rk_disp_stop();
		return ret;
	}
	running = m;
	*devp = dev;
	return 0;
}

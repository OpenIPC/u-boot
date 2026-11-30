/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Rockchip NVR display for a boot logo (RK3588, RK3568): the VOP2 and the
 * board's HDMI output, driver model video devices, started at one fixed
 * mode -- what bootlogo needs. The interface follows the HiSilicon NVRs'
 * hi_disp.h (openipc-hisilicon).
 */
#ifndef __RK_DISP_H
#define __RK_DISP_H

#include <linux/types.h>

struct udevice;
struct display_timing;

/* the modes rk_disp_start knows, NULL after the last */
const char *rk_disp_mode_name(int i);
/* a mode's size, without starting it */
int rk_disp_mode_size(const char *mode, int *width, int *height);
/*
 * Start the output, "720p60" etc.: the video device probed (again, if it
 * runs at another mode) at that mode. The device and its frame buffer
 * (ARGB8888, pitch width * 4) come back in *devp.
 */
int rk_disp_start(const char *mode, struct udevice **devp);
/* Turn the output off: the video and display devices removed */
void rk_disp_stop(void);
/* The VOP2 asks this for the mode: -ENOENT when bootlogo asked for none */
int rk_disp_get_timing(struct display_timing *timing);

/* Draw the OpenIPC logo on navy into an ARGB8888 frame (pitch w * 4). */
int rk_logo_draw(u32 *argb, int w, int h);

#endif

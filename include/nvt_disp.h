/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Novatek NA51068 (NT98321, NT98323) display: LCD310 at a fixed mode on
 * VGA and HDMI, one full-screen RGB picture on its first plane -- what a
 * boot logo needs.
 */
#ifndef __NVT_DISP_H
#define __NVT_DISP_H

#include <linux/types.h>
#include <linux/sizes.h>

/* the picture's buffer, below U-Boot: 1920x1080 in 32 bits fits */
#define NVT_DISP_BUF_SIZE	SZ_8M
phys_addr_t nvt_disp_buf(void);

/* the modes nvt_disp_start knows, NULL after the last */
const char *nvt_disp_mode_name(int i);
/* a mode's size, without starting it */
int nvt_disp_mode_size(const char *mode, int *width, int *height);
/* Start the output, "720p60" etc., on VGA and HDMI; the size comes back. */
int nvt_disp_start(const char *mode, int *width, int *height);
/* Show a picture of the screen's size, 32-bit RGB (0xAARRGGBB, pitch
 * width * 4). -ERANGE: not the screen's size. */
int nvt_disp_show(phys_addr_t rgb, int width, int height);
/* Turn the output off: the plane, the timing, HDMI. No-op if it is off. */
void nvt_disp_stop(void);
/* Whether the output is on (scanning nvt_disp_buf() out) */
bool nvt_disp_active(void);

/* HDMI transmitter on LCD310's output (nvt_hdmi.c) */
int nvt_hdmi_start(unsigned int pixclk_khz, int vic, int aspect);
void nvt_hdmi_stop(void);

/* Draw the OpenIPC logo on navy into a 32-bit frame (pitch w * 4). */
int nvt_logo_draw(u32 *rgb, int w, int h);

#endif

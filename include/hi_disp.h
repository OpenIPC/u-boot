/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * HiSilicon NVR display (Hi3536DV100, Hi3536CV100, Hi3521DV100/Hi3520DV400,
 * the Hi3520D dies: Hi3520DV100/DV200, Hi3515AV100; Hi3535): VGA and HDMI at a fixed
 * mode, one picture on a graphics layer (ARGB8888) or on the video layer
 * (a decoded JPEG, YUV 4:2:0 semi-planar) -- what a boot logo needs.
 */
#ifndef __HI_DISP_H
#define __HI_DISP_H

#include <linux/types.h>
#include <linux/sizes.h>

/* the picture's buffer at the top of DRAM: 1920x1080 ARGB8888 fits */
#define HI_DISP_BUF_SIZE	SZ_8M
phys_addr_t hi_disp_buf(void);

/* the modes hi_disp_start knows, NULL after the last */
const char *hi_disp_mode_name(int i);
/* a mode's size, without starting it */
int hi_disp_mode_size(const char *mode, int *width, int *height);
/* Whether a w x h picture (even, 16 or more) can be shown at the mode:
 * 0, -EINVAL (too small or odd), -ERANGE (larger than the screen). */
int hi_disp_fits(const char *mode, int w, int h);
/* Start the output, "720p60" etc., on VGA and HDMI; the size comes back. */
int hi_disp_start(const char *mode, int *width, int *height);
/* Show an ARGB8888 picture (pitch width * 4), centred, on the graphics
 * layer. -ERANGE: larger than the screen. */
int hi_disp_show_argb(phys_addr_t argb, int width, int height);
/* Show a YUV 4:2:0 semi-planar picture (luma, then chroma at
 * luma + stride * height rounded up to 16), centred, on the video layer.
 * -ERANGE: larger than the screen. */
int hi_disp_show_yuv(phys_addr_t luma, int width, int height, int stride);
/* Turn the output off: layers, HDMI TX, the device. No-op if it is off. */
void hi_disp_stop(void);
/* Whether the layers scan any of [addr, addr + len). */
bool hi_disp_shows(phys_addr_t addr, ulong len);
/* The layers off, the device running: nothing is read from the buffer. */
void hi_disp_hide(void);
/* The last picture shown before hi_disp_hide() shown again: only if its
 * bytes were not written since. */
int hi_disp_unhide(void);
/* The running mode's size; -ENODEV when the output is off. */
int hi_disp_size(int *width, int *height);

/* Draw the OpenIPC logo on navy into an ARGB8888 frame (pitch w * 4). */
int hi_logo_draw(u32 *argb, int w, int h);

/*
 * Decode the baseline JPEG at jpeg (128-byte aligned; at most max bytes
 * are read) with the hardware decoder into out (out_size bytes), as YUV
 * 4:2:0 semi-planar. Its size and luma stride come back. -E2BIG: it
 * needs more than out_size, and nothing was written.
 */
int hi_jpegd_decode(const void *jpeg, ulong max, phys_addr_t out,
		    ulong out_size, int *width, int *height, int *stride);
/*
 * The baseline JPEG at jpeg checked as hi_jpegd_decode() checks it, without
 * decoding: its size, and the output room the decoder needs, come back.
 */
int hi_jpegd_info(const void *jpeg, ulong max, int *width, int *height,
		  ulong *need);

#endif

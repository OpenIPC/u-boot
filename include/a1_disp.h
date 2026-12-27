/* SPDX-License-Identifier: GPL-2.0+ */
#ifndef __A1_DISP_H
#define __A1_DISP_H

#include <linux/types.h>

/* the modes, NULL after the last */
const char *a1_disp_mode_name(int i);
int a1_disp_mode_size(const char *mode, int *width, int *height);
/* show an ARGB8888 frame of the mode's size on HDMI and VGA */
int a1_disp_start(const char *mode, const u32 *frame);
void a1_disp_stop(void);

/* draw the OpenIPC logo into an ARGB8888 frame */
int a1_logo_draw(u32 *argb, int w, int h);

#endif

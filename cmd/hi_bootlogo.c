// SPDX-License-Identifier: GPL-2.0+
/*
 * bootlogo: a picture on the HDMI and VGA outputs of HiSilicon NVR SoCs
 * (Hi3536DV100, Hi3536CV100, Hi3521DV100/Hi3520DV400; Hi3520DV100/DV200,
 * Hi3515AV100, Hi3535, Hi3521V100 and Hi3520AV100 without JPEG), as on the
 * SigmaStar SSR621Q
 * (cmd/ms_bootlogo.c on openipc-sigmastar): same command, same env.
 *
 *   bootlogo [mode]          the OpenIPC logo, drawn at the mode's size
 *   bootlogo <addr> [mode]   a baseline JPEG at addr (loaded there by any
 *                            command: sf read, tftp, fatload ...; 128-byte
 *                            aligned, as ${baseaddr}), decoded by the
 *                            SoC's JPEG decoder, at most the screen's size,
 *                            centred
 *   bootlogo modes           the modes
 *   bootlogo off             the outputs off
 *
 * mode: 720p60 (default, or $dispmode: the mode the most monitors accept),
 * 720p50, 1080p60, 1080p50, 1280x1024, 1024x768, 1440x900.
 *
 * The picture lives in the top 8 MiB of DRAM (hi_disp_buf()), and the
 * outputs are turned off before Linux starts: see hi_disp.c. A new picture
 * goes to the half the shown one leaves free (pick()), so a failed decode
 * leaves the screen as it was; one that needs the whole buffer hides the
 * shown picture first, and the drawn logo comes back if it fails.
 */
#include <common.h>
#include <command.h>
#include <env.h>
#include <mapmem.h>
#include <cpu_func.h>
#include <hi_disp.h>

#define JPEG_MAX	SZ_4M

/*
 * Where to write a picture of len bytes: clear of what the layers read
 * now, so that no picture is ever seen half written. The half of the
 * buffer the shown picture leaves free, else the whole buffer with the
 * layers off (*hidden set). The room there comes back in *room.
 */
static phys_addr_t pick(phys_addr_t buf, ulong len, ulong *room, bool *hidden)
{
	const ulong half = HI_DISP_BUF_SIZE / 2;

	if (len <= half && hi_disp_shows(buf, HI_DISP_BUF_SIZE)) {
		*room = half;
		if (!hi_disp_shows(buf, half))
			return buf;
		if (!hi_disp_shows(buf + half, half))
			return buf + half;
	}
	if (hi_disp_shows(buf, HI_DISP_BUF_SIZE)) {
		hi_disp_hide();
		*hidden = true;
	}
	*room = HI_DISP_BUF_SIZE;
	return buf;
}

/* The drawn logo at w x h, written where pick() says; its address back. */
static int draw(phys_addr_t base, int w, int h, phys_addr_t *at, bool *hidden)
{
	ulong room;
	bool hid = false;
	phys_addr_t buf = pick(base, (ulong)w * h * 4, &room, &hid);

	if (hi_logo_draw(map_sysmem(buf, room), w, h)) {
		printf("bootlogo: drawing failed\n");
		/* it fails before writing a pixel: what it hid is intact */
		if (hid)
			hi_disp_unhide();
		return -ENOMEM;
	}
	*hidden |= hid;
	/* the display reads it by DMA */
	flush_dcache_range(buf, buf + w * h * 4);
	*at = buf;
	return 0;
}

static int is_mode(const char *s)
{
	int w, h;

	return !hi_disp_mode_size(s, &w, &h);
}

static int do_bootlogo(struct cmd_tbl *cmdtp, int flag, int argc,
		       char *const argv[])
{
	const char *mode = NULL, *addr = NULL;
	phys_addr_t base, buf;
	bool hidden = false;
	int w, h, dw, dh, stride = 0, i, ret;

	if (argc > 1 && !strcmp(argv[1], "modes")) {
		for (i = 0; hi_disp_mode_name(i); i++)
			printf("%s\n", hi_disp_mode_name(i));
		return 0;
	}
	if (argc > 1 && !strcmp(argv[1], "off")) {
		hi_disp_stop();
		return 0;
	}
	for (i = 1; i < argc; i++) {
		if (is_mode(argv[i]))
			mode = argv[i];
		else if (!addr)
			addr = argv[i];
		else
			return CMD_RET_USAGE;
	}
	if (!mode)
		mode = env_get("dispmode");
	if (!mode)
		mode = "720p60";
	if (hi_disp_mode_size(mode, &dw, &dh)) {
		printf("bootlogo: unknown mode %s (bootlogo modes)\n", mode);
		return CMD_RET_FAILURE;
	}
#ifndef CONFIG_HI_JPEGD
	if (addr) {
		printf("bootlogo: built without the JPEG decoder\n");
		return CMD_RET_FAILURE;
	}
#endif

	base = hi_disp_buf();
	if (addr) {
#ifdef CONFIG_HI_JPEGD
		ulong room, need;
		const void *jpeg = map_sysmem(hextoul(addr, NULL), JPEG_MAX);

		/*
		 * Every check before anything on screen is touched: the
		 * headers and the size against the mode first, then the
		 * room it needs: a free half, else the whole buffer.
		 */
		if (hi_jpegd_info(jpeg, JPEG_MAX, &w, &h, &need))
			return CMD_RET_FAILURE;
		/* the video layer shows even sizes, 16 and up */
		ret = hi_disp_fits(mode, w & ~1, h & ~1);
		if (ret) {
			printf("bootlogo: JPEG %ux%u is %s %s\n", w, h,
			       ret == -ERANGE ? "larger than" :
			       "too small to show on", mode);
			return CMD_RET_FAILURE;
		}
		buf = pick(base, need, &room, &hidden);
		ret = hi_jpegd_decode(jpeg, JPEG_MAX, buf, room, &w, &h,
				      &stride);
		if (ret) {
			/*
			 * What was on screen is still there, unless the
			 * decoder needed its memory: then the drawn logo
			 * comes back rather than a blank or half picture.
			 */
			if (hidden && !hi_disp_size(&w, &h) &&
			    !draw(base, w, h, &buf, &hidden) &&
			    !hi_disp_show_argb(buf, w, h))
				printf("bootlogo: the OpenIPC logo again\n");
			return CMD_RET_FAILURE;
		}
#endif
	} else {
		w = dw;
		h = dh;
		if (draw(base, w, h, &buf, &hidden))
			return CMD_RET_FAILURE;
	}

	/* checked above: hi_disp_start() takes the old picture away */
	if (hi_disp_start(mode, &dw, &dh))
		return CMD_RET_FAILURE;
	ret = addr ? hi_disp_show_yuv(buf, w, h, stride) :
		     hi_disp_show_argb(buf, w, h);
	if (ret) {
		printf("bootlogo: %ux%u cannot be shown on %s\n", w, h, mode);
		/* not to leave the screen blank */
		if (addr && !draw(base, dw, dh, &buf, &hidden) &&
		    !hi_disp_show_argb(buf, dw, dh))
			printf("bootlogo: the OpenIPC logo instead\n");
		return CMD_RET_FAILURE;
	}
	printf("bootlogo: %s %ux%u on %s\n", addr ? "JPEG" : "OpenIPC logo",
	       w, h, mode);
	return 0;
}

U_BOOT_CMD(bootlogo, 3, 0, do_bootlogo,
	   "boot logo on HDMI and VGA (HiSilicon NVR)",
	   "[mode]         - the OpenIPC logo\n"
	   "bootlogo <addr> [mode]  - the baseline JPEG at addr\n"
	   "bootlogo modes          - the output modes (default $dispmode, else 720p60)\n"
	   "bootlogo off            - the outputs off (done before Linux starts)");

// SPDX-License-Identifier: GPL-2.0+
/*
 * bootlogo: a picture on the HDMI output of Rockchip NVR SoCs (RK3588,
 * RK3568), as on the HiSilicon NVRs (cmd/hi_bootlogo.c on
 * openipc-hisilicon) and the SigmaStar SSR621Q (cmd/ms_bootlogo.c on
 * openipc-sigmastar): same command, same env.
 *
 *   bootlogo [mode]          the OpenIPC logo, drawn at the mode's size
 *   bootlogo <addr> [mode]   a BMP at addr (loaded there by any command:
 *                            tftp, fatload ...; gzip-compressed too), at
 *                            most the screen's size, centred on black.
 *                            Not a JPEG: these SoCs' U-Boot has no JPEG
 *                            decoder
 *   bootlogo modes           the modes
 *   bootlogo off             the output off
 *
 * mode: 720p60 (default, or $dispmode: the mode the most monitors accept),
 * 720p50, 1080p60, 1080p50, 1280x1024, 1024x768, 1440x900.
 *
 * The picture is the video device's frame buffer, which U-Boot reserves
 * below itself; the output is turned off before Linux starts: see
 * drivers/video/rockchip/rk_disp.c.
 */
#include <command.h>
#include <dm.h>
#include <env.h>
#include <rk_disp.h>
#include <splash.h>
#include <vsprintf.h>
#include <video.h>
#include <cpu_func.h>
#include <bmp_layout.h>
#include <mapmem.h>
#include <asm/unaligned.h>
#include <linux/kernel.h>
#include <linux/errno.h>

static int is_mode(const char *s)
{
	int w, h;

	return !rk_disp_mode_size(s, &w, &h);
}

/* a hexadecimal address, all of the argument: else not one */
static int parse_addr(const char *s, ulong *addr)
{
	char *end;

	if (!*s)
		return -EINVAL;
	*addr = hextoul(s, &end);
	return *end ? -EINVAL : 0;
}

#if CONFIG_IS_ENABLED(BMP)
/*
 * An uncompressed BMP whose header, pixel offset and pixel rows lie
 * within $filesize, when the command that loaded it set that: the
 * renderer trusts the header's fields. A gzip-compressed one is checked
 * by the renderer's gunzip, which allocates what it unpacks.
 */
static int bmp_fits_file(ulong addr)
{
	struct bmp_image *bmp = map_sysmem(addr, 0);
	ulong size = env_get_hex("filesize", 0);
	ulong off, w, h, bpp, stride;

	if (bmp->header.signature[0] != 'B' || bmp->header.signature[1] != 'M')
		return 0;
	if (!size)
		return 0;
	off = get_unaligned_le32(&bmp->header.data_offset);
	w = get_unaligned_le32(&bmp->header.width);
	h = abs((int)get_unaligned_le32(&bmp->header.height));
	bpp = get_unaligned_le16(&bmp->header.bit_count);
	stride = ALIGN(w * bpp / 8, 4);
	if (size < sizeof(bmp->header) || off > size ||
	    (u64)stride * h > size - off) {
		printf("bootlogo: BMP at %lx is larger than its %lu bytes\n",
		       addr, size);
		return -EINVAL;
	}
	return 0;
}
#endif

static int do_bootlogo(struct cmd_tbl *cmdtp, int flag, int argc,
		       char *const argv[])
{
	const char *mode = NULL, *addr = NULL;
	ulong bmp_addr = 0;
	struct video_priv *vid;
	struct udevice *dev;
	int w, h, i, ret;

	if (argc > 1 && !strcmp(argv[1], "modes")) {
		for (i = 0; rk_disp_mode_name(i); i++)
			printf("%s\n", rk_disp_mode_name(i));
		return 0;
	}
	if (argc > 1 && !strcmp(argv[1], "off")) {
		rk_disp_stop();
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
	if (rk_disp_mode_size(mode, &w, &h)) {
		printf("bootlogo: unknown mode %s (bootlogo modes)\n", mode);
		return CMD_RET_FAILURE;
	}
	if (addr && parse_addr(addr, &bmp_addr)) {
		printf("bootlogo: %s is neither a mode nor an address (bootlogo modes)\n",
		       addr);
		return CMD_RET_USAGE;
	}
	if (addr && !IS_ENABLED(CONFIG_BMP)) {
		printf("bootlogo: built without BMP support\n");
		return CMD_RET_FAILURE;
	}
#if CONFIG_IS_ENABLED(BMP)
	if (addr && bmp_fits_file(bmp_addr))
		return CMD_RET_FAILURE;
#endif

	if (rk_disp_start(mode, &dev))
		return CMD_RET_FAILURE;
	vid = dev_get_uclass_priv(dev);
	if (vid->xsize != w || vid->ysize != h ||
	    vid->bpix != VIDEO_BPP32) {
		printf("bootlogo: %s runs at %ux%u, not %s\n", dev->name,
		       vid->xsize, vid->ysize, mode);
		goto fail;
	}

	if (addr) {
#if CONFIG_IS_ENABLED(BMP)
		/* black around a picture smaller than the screen */
		video_clear(dev);
		ret = bmp_display(bmp_addr, BMP_ALIGN_CENTER, BMP_ALIGN_CENTER);
		if (ret) {
			printf("bootlogo: no BMP at %s that fits %s (%d)\n",
			       addr, mode, ret);
			goto fail;
		}
#endif
	} else if (rk_logo_draw(vid->fb, w, h)) {
		printf("bootlogo: drawing failed\n");
		goto fail;
	}
	/* the VOP2 reads it by DMA */
	flush_dcache_range((ulong)vid->fb,
			   (ulong)vid->fb + (ulong)vid->line_length * h);

	printf("bootlogo: %s %ux%u on %s\n", addr ? "BMP" : "OpenIPC logo",
	       w, h, mode);
	return 0;

fail:
	/* no output left running with a blank or half-drawn picture */
	rk_disp_stop();
	return CMD_RET_FAILURE;
}

U_BOOT_CMD(bootlogo, 3, 0, do_bootlogo,
	   "boot logo on HDMI (Rockchip NVR)",
	   "[mode]         - the OpenIPC logo\n"
	   "bootlogo <addr> [mode]  - the BMP at addr\n"
	   "bootlogo modes          - the output modes (default $dispmode, else 720p60)\n"
	   "bootlogo off            - the output off (done before Linux starts)");

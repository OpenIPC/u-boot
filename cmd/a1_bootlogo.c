// SPDX-License-Identifier: GPL-2.0+
/*
 * bootlogo: a picture on the HDMI and VGA outputs of the Ingenic A1, the
 * same command and environment as on the other NVR SoCs
 * (cmd/hi_bootlogo.c on openipc-hisilicon).
 */
#include <common.h>
#include <a1_disp.h>
#include <bmp_layout.h>
#include <command.h>
#include <env.h>
#include <malloc.h>
#include <mapmem.h>
#include <asm/unaligned.h>

static u32 *shown;

/* an uncompressed 24 or 32 bit BMP, centred on black */
static int bmp_draw(ulong addr, u32 *frame, int w, int h)
{
	const struct bmp_header *hdr = map_sysmem(addr, 0);
	const u8 *src = (const u8 *)hdr;
	ulong size = env_get_hex("filesize", 0);
	int bw, bh, bpp, x, y, x0, y0;
	bool down;
	u32 off, stride;

	if (src[0] != 'B' || src[1] != 'M') {
		printf("bootlogo: no BMP at %lx\n", addr);
		return -EINVAL;
	}
	bw = get_unaligned_le32(&hdr->width);
	bh = get_unaligned_le32(&hdr->height);
	bpp = get_unaligned_le16(&hdr->bit_count);
	off = get_unaligned_le32(&hdr->data_offset);
	down = bh < 0;
	if (down)
		bh = -bh;
	if ((bpp != 24 && bpp != 32) ||
	    (get_unaligned_le32(&hdr->compression) &&
	     get_unaligned_le32(&hdr->compression) != 3)) {
		printf("bootlogo: only uncompressed 24 and 32 bit BMPs\n");
		return -EINVAL;
	}
	if (bw < 1 || bh < 1 || bw > w || bh > h) {
		printf("bootlogo: BMP %dx%d does not fit %dx%d\n", bw, bh, w, h);
		return -ERANGE;
	}
	bpp /= 8;
	stride = ALIGN(bw * bpp, 4);
	if (size && (off > size || stride * bh > size - off)) {
		printf("bootlogo: the BMP is larger than its %lu bytes\n", size);
		return -EINVAL;
	}

	memset(frame, 0, w * h * 4);
	x0 = (w - bw) / 2;
	y0 = (h - bh) / 2;
	for (y = 0; y < bh; y++) {
		const u8 *p = src + off + stride * (down ? y : bh - 1 - y);
		u32 *d = frame + (y0 + y) * w + x0;

		for (x = 0; x < bw; x++, p += bpp)
			*d++ = p[2] << 16 | p[1] << 8 | p[0];
	}
	return 0;
}

static int do_bootlogo(struct cmd_tbl *cmdtp, int flag, int argc,
		       char *const argv[])
{
	const char *mode = NULL, *addr = NULL;
	ulong bmp = 0;
	u32 *frame;
	int w, h, i, ret;

	if (argc > 1 && !strcmp(argv[1], "modes")) {
		for (i = 0; a1_disp_mode_name(i); i++)
			printf("%s\n", a1_disp_mode_name(i));
		return 0;
	}
	if (argc > 1 && !strcmp(argv[1], "off")) {
		a1_disp_stop();
		free(shown);
		shown = NULL;
		return 0;
	}
	for (i = 1; i < argc; i++) {
		if (!a1_disp_mode_size(argv[i], &w, &h))
			mode = argv[i];
		else if (!addr && !strict_strtoul(argv[i], 16, &bmp))
			addr = argv[i];
		else
			return CMD_RET_USAGE;
	}
	if (!mode)
		mode = env_get("dispmode");
	if (!mode)
		mode = "720p60";
	if (a1_disp_mode_size(mode, &w, &h)) {
		printf("bootlogo: unknown mode %s (bootlogo modes)\n", mode);
		return CMD_RET_FAILURE;
	}

	frame = memalign(64, w * h * 4);
	if (!frame) {
		printf("bootlogo: no memory\n");
		return CMD_RET_FAILURE;
	}
	ret = addr ? bmp_draw(bmp, frame, w, h) : a1_logo_draw(frame, w, h);
	if (!ret)
		ret = a1_disp_start(mode, frame);
	if (ret) {
		free(frame);
		return CMD_RET_FAILURE;
	}
	free(shown);
	shown = frame;
	printf("bootlogo: %s on %s\n", addr ? "BMP" : "OpenIPC logo", mode);
	return 0;
}

U_BOOT_CMD(bootlogo, 3, 0, do_bootlogo,
	   "boot logo on HDMI and VGA",
	   "[mode]         - the OpenIPC logo\n"
	   "bootlogo <addr> [mode]  - the BMP at addr\n"
	   "bootlogo modes          - the output modes (default $dispmode, else 720p60)\n"
	   "bootlogo off            - the outputs off (done before Linux starts)");

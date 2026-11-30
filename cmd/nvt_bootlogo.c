// SPDX-License-Identifier: GPL-2.0+
/*
 * bootlogo: a picture on the HDMI and VGA outputs of the Novatek NA51068
 * (NT98321, NT98323), as on the HiSilicon NVRs (cmd/hi_bootlogo.c on
 * openipc-hisilicon) and the SigmaStar SSR621Q (cmd/ms_bootlogo.c on
 * openipc-sigmastar): same command, same env, without the JPEG.
 *
 *   bootlogo [mode]   the OpenIPC logo, drawn at the mode's size
 *   bootlogo modes    the modes
 *   bootlogo off      the outputs off
 *
 * mode: 720p60 (default, or $dispmode: the mode the most monitors accept),
 * 720p50, 1080p60, 1080p50, 1280x1024, 1024x768, 1440x900.
 *
 * The picture lives below U-Boot (nvt_disp_buf()), and the outputs are
 * turned off before Linux starts: see nvt_disp.c.
 */
#include <common.h>
#include <command.h>
#include <env.h>
#include <mapmem.h>
#include <cpu_func.h>
#include <nvt_disp.h>

static int do_bootlogo(struct cmd_tbl *cmdtp, int flag, int argc,
		       char *const argv[])
{
	const char *mode;
	phys_addr_t buf = nvt_disp_buf();
	int w, h, i;

	if (argc > 2)
		return CMD_RET_USAGE;
	if (argc > 1 && !strcmp(argv[1], "modes")) {
		for (i = 0; nvt_disp_mode_name(i); i++)
			printf("%s\n", nvt_disp_mode_name(i));
		return 0;
	}
	if (argc > 1 && !strcmp(argv[1], "off")) {
		nvt_disp_stop();
		return 0;
	}
	mode = argc > 1 ? argv[1] : env_get("dispmode");
	if (!mode)
		mode = "720p60";
	if (nvt_disp_mode_size(mode, &w, &h)) {
		printf("bootlogo: unknown mode %s (bootlogo modes)\n", mode);
		return CMD_RET_FAILURE;
	}
	if (nvt_logo_draw(map_sysmem(buf, NVT_DISP_BUF_SIZE), w, h)) {
		printf("bootlogo: drawing failed\n");
		return CMD_RET_FAILURE;
	}
	/* the display reads it by DMA */
	flush_dcache_range(buf, buf + w * h * 4);

	if (nvt_disp_start(mode, &w, &h) || nvt_disp_show(buf, w, h))
		return CMD_RET_FAILURE;
	printf("bootlogo: OpenIPC logo %ux%u on %s\n", w, h, mode);
	return 0;
}

U_BOOT_CMD(bootlogo, 2, 0, do_bootlogo,
	   "boot logo on HDMI and VGA (Novatek NA51068)",
	   "[mode]  - the OpenIPC logo\n"
	   "bootlogo modes   - the output modes (default $dispmode, else 720p60)\n"
	   "bootlogo off     - the outputs off (done before Linux starts)");

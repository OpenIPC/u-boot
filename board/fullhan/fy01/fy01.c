// SPDX-License-Identifier: GPL-2.0+
/*
 * Recorders on Molchip's FY01 (MC6630, MC6830). The first stage has set the
 * pads; what is left for the board is OpenIPC's boot layer.
 */

#include <common.h>
#include <init.h>
#include <openipc.h>
#include <asm/global_data.h>

DECLARE_GLOBAL_DATA_PTR;

int board_init(void)
{
	gd->bd->bi_boot_params = CONFIG_SYS_SDRAM_BASE + 0x100;
	return 0;
}

int misc_init_r(void)
{
	return openipc_helper();
}

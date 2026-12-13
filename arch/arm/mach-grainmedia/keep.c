// SPDX-License-Identifier: GPL-2.0+
/*
 * The boot counter, and GM8126's ramoops, at the end of the DDR: the kernels
 * reserve them (GM8135/GM8136 the page bootcount= names, GM8126 its tree).
 */

#include <common.h>
#include <bootcount.h>
#include <bootm.h>
#include <init.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <linux/kernel.h>
#include <linux/sizes.h>

DECLARE_GLOBAL_DATA_PTR;

/* GM8135/GM8136's Linux 3.3 has no pstore ramoops */
#ifdef CONFIG_GRAINMEDIA_GM8126
#define GM_KEEP_RAMOOPS_SIZE	0x8000
#else
#define GM_KEEP_RAMOOPS_SIZE	0
#endif
#define GM_KEEP_SIZE		(GM_KEEP_RAMOOPS_SIZE + SZ_4K)

static ulong gm_keep_base(void)
{
	return CONFIG_SYS_SDRAM_BASE + gd->ram_size - GM_KEEP_SIZE;
}

static ulong gm_bootcount_word(void)
{
	return gm_keep_base() + GM_KEEP_RAMOOPS_SIZE;
}

void bootcount_store(ulong a)
{
	writel((CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000) | (a & 0xffff),
	       gm_bootcount_word());
}

ulong bootcount_load(void)
{
	u32 v = readl(gm_bootcount_word());

	if ((v & 0xffff0000) != (CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000))
		return 0;
	return v & 0xffff;
}

ulong board_get_usable_ram_top(ulong total_size)
{
	return min_t(ulong, gd->ram_top, gm_keep_base());
}

int board_fixup_cmdline(char *buf, int maxlen)
{
	char *p = buf;
	int len = strlen(buf);

	while ((p = strstr(p, "bootcount="))) {
		if (p == buf || p[-1] == ' ')
			return 0;
		p++;
	}
	if (snprintf(buf + len, maxlen - len, " bootcount=0x%lx",
		     gm_bootcount_word()) >= maxlen - len) {
		buf[len] = '\0';
		printf("bootcount: no room on the command line, dropped\n");
		writel(0, gm_bootcount_word());
	}
	return 0;
}

// SPDX-License-Identifier: GPL-2.0+
/*
 * The boot counter and ramoops: 36 KiB kept from Linux, past its mem=.
 */

#include <common.h>
#include <bootcount.h>
#include <bootm.h>
#include <init.h>
#include <vsprintf.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <linux/kernel.h>
#include <linux/sizes.h>

DECLARE_GLOBAL_DATA_PTR;

#define SUNXI_KEEP_SIZE		0x9000
#define SUNXI_KEEP_RAMOOPS_SIZE	0x8000
/* V851s: the kernel's tree reserves 0x43C00000 to the DDR's end for the E907 */
#define SUNXI_V851S_E907_BASE	0x43C00000

static ulong sunxi_keep_end(void)
{
	if (IS_ENABLED(CONFIG_MACH_SUN8I_V851S))
		return SUNXI_V851S_E907_BASE;
	return CONFIG_SYS_SDRAM_BASE + gd->ram_size;
}

static ulong sunxi_keep_base(void)
{
	return sunxi_keep_end() - SUNXI_KEEP_SIZE;
}

static ulong sunxi_bootcount_word(void)
{
	return sunxi_keep_base() + SUNXI_KEEP_RAMOOPS_SIZE;
}

void bootcount_store(ulong a)
{
	writel((CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000) | (a & 0xffff),
	       sunxi_bootcount_word());
}

ulong bootcount_load(void)
{
	u32 v = readl(sunxi_bootcount_word());

	if ((v & 0xffff0000) != (CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000))
		return 0;
	return v & 0xffff;
}

ulong board_get_usable_ram_top(ulong total_size)
{
	return min_t(ulong, gd->ram_top, sunxi_keep_base());
}

static char *find_arg(char *buf, const char *name)
{
	char *p = buf;

	while ((p = strstr(p, name))) {
		if (p == buf || p[-1] == ' ')
			return p;
		p++;
	}
	return NULL;
}

int board_fixup_cmdline(char *buf, int maxlen)
{
	ulong keep = sunxi_keep_base() - CONFIG_SYS_SDRAM_BASE, mem;
	char tail[112], memarg[24], *m, *e = NULL;
	int len = strlen(buf), tl, ml = 0, old = 0;

	if (find_arg(buf, "bootcount="))
		return 0;
	m = find_arg(buf, "mem=");
	if (m) {
		mem = ustrtoul(m + 4, &e, 0);
		if (*e && *e != ' ')
			goto drop;
		old = e - m;
		if (mem > keep)
			ml = snprintf(memarg, sizeof(memarg), "mem=%luK",
				      keep >> 10);
	} else {
		ml = snprintf(memarg, sizeof(memarg), " mem=%luK", keep >> 10);
	}
	tl = snprintf(tail, sizeof(tail),
		      " bootcount=0x%lx ramoops.mem_address=0x%lx ramoops.mem_size=0x%x",
		      sunxi_bootcount_word(), sunxi_keep_base(),
		      SUNXI_KEEP_RAMOOPS_SIZE);
	if (len - (ml ? old : 0) + ml + tl >= maxlen)
		goto drop;
	if (m && ml) {
		memmove(m + ml, e, strlen(e) + 1);
		memcpy(m, memarg, ml);
	} else if (ml) {
		strcat(buf, memarg);
	}
	strcat(buf, tail);
	return 0;
drop:
	printf("bootcount: no room on the command line, dropped\n");
	writel(0, sunxi_bootcount_word());
	return 0;
}

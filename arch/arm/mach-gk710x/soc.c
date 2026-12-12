// SPDX-License-Identifier: GPL-2.0+
/*
 * Goke GK7101 / GK7102: clocks, timer, reset and DRAM size.
 */

#include <common.h>
#include <bootcount.h>
#include <bootm.h>
#include <cpu_func.h>
#include <init.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <asm/arch/gk710x.h>
#include <linux/sizes.h>

DECLARE_GLOBAL_DATA_PTR;

int arch_cpu_init(void)
{
	/*
	 * The CPU PLL and the UART divider as the vendor U-Boot sets them
	 * (arm_freq 0x00112032 and REG_PLL_SCALER_UART 1), in silicon bit
	 * order: the HAL permutes the PLL word on its way to the register.
	 * On the GK710xS the boot header sets the PLLs, and the vendor U-Boot
	 * leaves them alone.
	 */
#ifndef CONFIG_GK710X_S
	writel(0x01203201, GK_RCT_PLL_CORE);
#else
	/*
	 * The GK7102C boot header starts the watchdog (about 10 s); nothing
	 * here feeds it. reset_cpu() programs it again when it is needed.
	 */
	writel(0, GK_WDT_CTRL);
#endif
	writel(1, GK_RCT_SCALER_UART);
	return 0;
}

int timer_init(void)
{
	u32 ctrl = readl(GK_TIMER_CTRL) & ~GK_TIMER1_CTRL_MASK;

	/* Timer 1, free running over the whole 32 bits for lib/time.c */
	writel(ctrl, GK_TIMER_CTRL);
	writel(0xffffffff, GK_TIMER1_STATUS);
	writel(0xffffffff, GK_TIMER1_RELOAD);
	writel(ctrl | GK_TIMER1_CTRL_EN, GK_TIMER_CTRL);
	gd->arch.tbl = 0;
	gd->arch.tbu = 0;
	return 0;
}

void reset_cpu(void)
{
	writel(0xff, GK_WDT_RELOAD);
	writel(GK_WDT_MAGIC, GK_WDT_RESTART);
	writel(GK_WDT_CTRL_RESET, GK_WDT_CTRL);
	while (1)
		;
}

/* The boot header's DDR controller set-up tells the 128 MiB GK7101 apart */
int dram_init(void)
{
	ulong max = readl(GK_DDRC_CFG) == GK_DDRC_CFG_128M ? SZ_128M : SZ_64M;

	gd->ram_size = get_ram_size((long *)GK_DDR_BASE, max);
	return 0;
}

/* The top 64 KiB carry the GPIO map to the kernel: keep U-Boot below it */
ulong board_get_usable_ram_top(ulong total_size)
{
	return gd->ram_top - GK_USR_SIZE;
}

/* The boot counter: the last page of the DDR, past the GPIO map in the top 64 KiB */
static ulong gk_bootcount_word(void)
{
	return GK_DDR_BASE + gd->ram_size - SZ_4K;
}

void bootcount_store(ulong a)
{
	writel((CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000) | (a & 0xffff),
	       gk_bootcount_word());
}

ulong bootcount_load(void)
{
	u32 v = readl(gk_bootcount_word());

	if ((v & 0xffff0000) != (CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000))
		return 0;
	return v & 0xffff;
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
		     gk_bootcount_word()) >= maxlen - len) {
		buf[len] = '\0';
		printf("bootcount: no room on the command line, dropped\n");
		writel(0, gk_bootcount_word());
	}
	return 0;
}

#ifdef CONFIG_DISPLAY_CPUINFO
int print_cpuinfo(void)
{
	printf("CPU:   Goke %s\n", CONFIG_PRODUCT_SOC);
	return 0;
}
#endif

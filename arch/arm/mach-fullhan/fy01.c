// SPDX-License-Identifier: GPL-2.0+
/*
 * Molchip FY01 (MC6630, MC6830): timer, reset, DRAM size, the boot counter.
 *
 * Written from the MC6630 SDK V1.3.0's U-Boot 2017.09 (board/molchip/fy01,
 * arch/arm/mach-molchip). The first stage, board/fullhan/fy01boot, has set
 * up the clocks, the pads and the DDR.
 */

#include <common.h>
#include <bootcount.h>
#include <cpu_func.h>
#include <init.h>
#include <time.h>
#include <asm/cache.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <asm/arch/fy01.h>
#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/sizes.h>

DECLARE_GLOBAL_DATA_PTR;

int arch_cpu_init(void)
{
	setbits_le32(FY_APB_CLK, FY_APB_CKG_SYST);
	setbits_le32(FY_APB_BUS_CLK, FY_APB_BUS_SYST);
	setbits_le32(FY_CPU_CORE, FY_CPU_CNT_EN);
	writel(1, FY_APB_14);
	writel(readl(FY_ROM_CHIP_ID), FY_APB_CHIP_ID);
	return 0;
}

static u64 cntpct(void)
{
	u64 v;

	asm volatile("isb\n\tmrrc p15, 0, %Q0, %R0, c14" : "=r" (v));
	return v;
}

/*
 * The generic timer counts the CPU's clock, not a crystal's: the vendor
 * kernel's device tree says 1308 MHz. Rather than trust that a board's PLL
 * is set so, count it over 20 of the system timer's milliseconds, and
 * round to the PLL's whole MHz. Linux takes the rate from CNTFRQ.
 */
int timer_init(void)
{
	u32 t = readl(FY_SYSTIMER);
	u64 start;

	while (readl(FY_SYSTIMER) == t)
		;
	start = cntpct();
	while (readl(FY_SYSTIMER) - t < 21)
		;
	gd->arch.timer_rate_hz =
		DIV_ROUND_CLOSEST((u32)(cntpct() - start), 20000) * 1000000;
	/* Writable in the secure state only, which this is */
	asm volatile("mcr p15, 0, %0, c14, c0, 0" :
		     : "r" ((u32)gd->arch.timer_rate_hz));
	return 0;
}

uint64_t notrace get_ticks(void)
{
	return cntpct();
}

ulong notrace get_tbclk(void)
{
	return gd->arch.timer_rate_hz;
}

void reset_cpu(void)
{
	setbits_le32(FY_APB_CLK, FY_APB_CKG_WDT);
	setbits_le32(FY_APB_BUS_CLK, FY_APB_BUS_WDT);
	writel(1, FY_WDT_LOAD);
	writel(FY_WDT_RUN | FY_WDT_NEW | FY_WDT_RESET, FY_WDT_CTRL);
	while (1)
		;
}

/* The flash controller's clock, 91.4 MHz, and reset */
void fy_spic_init(void)
{
	writel(2, FY_CLK_SPIC_SEL);
	setbits_le32(FY_APB_BUS_CLK, FY_APB_BUS_SPIC);
	setbits_le32(FY_AHB_CLK, FY_AHB_CKG_SPIC | FY_AHB_CKG_SPIC_SSI);
	setbits_le32(FY_AHB_RST, FY_AHB_RST_SPIC);
	udelay(10);
	clrbits_le32(FY_AHB_RST, FY_AHB_RST_SPIC);
}

/* Of the embedded Ethernet PHY; its registers go back to their defaults */
void fy_ephy_clk_reset(void)
{
	clrbits_le32(FY_ANA_EPHY_CLK, FY_EPHY_CLK_EN);
	mdelay(100);
	setbits_le32(FY_ANA_EPHY_CLK, FY_EPHY_CLK_EN);
	mdelay(20);
}

int dram_init(void)
{
	gd->ram_size = get_ram_size((long *)FY_DDR_BASE, CONFIG_FH_DDR_MAX);
	return 0;
}

int dram_init_banksize(void)
{
	gd->bd->bi_dram[0].start = FY_DDR_BASE;
	gd->bd->bi_dram[0].size = gd->ram_size;
	return 0;
}

#if !CONFIG_IS_ENABLED(SYS_DCACHE_OFF)
void enable_caches(void)
{
	dcache_enable();
}
#endif

/*
 * The end of the DDR is kept from Linux (mem=), from the media zone
 * (load_fullhan stops it there) and from U-Boot itself: 32 KiB of ramoops,
 * then the page of the boot counter, which the firmware clears through
 * /dev/mem once it is up. The kernel's command line names both.
 */
#define FY_KEEP_RAMOOPS_SIZE	0x8000
#define FY_KEEP_SIZE		(FY_KEEP_RAMOOPS_SIZE + SZ_4K)

static ulong fy_keep_base(void)
{
	return FY_DDR_BASE + gd->ram_size - FY_KEEP_SIZE;
}

ulong board_get_usable_ram_top(ulong total_size)
{
	return min_t(ulong, gd->ram_top, ALIGN_DOWN(fy_keep_base(), SZ_1M));
}

#ifdef CONFIG_BOOTCOUNT_LIMIT
static ulong fy_bootcount_word(void)
{
	return fy_keep_base() + FY_KEEP_RAMOOPS_SIZE;
}

void bootcount_store(ulong a)
{
	ulong w = fy_bootcount_word();

	writel((CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000) | (a & 0xffff), w);
	flush_dcache_range(ALIGN_DOWN(w, ARCH_DMA_MINALIGN),
			   ALIGN_DOWN(w, ARCH_DMA_MINALIGN) + ARCH_DMA_MINALIGN);
}

ulong bootcount_load(void)
{
	u32 v = readl(fy_bootcount_word());

	if ((v & 0xffff0000) != (CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000))
		return 0;
	return v & 0xffff;
}

int board_fixup_cmdline(char *buf, int maxlen)
{
	int len = strlen(buf), n;

	if (!strncmp(buf, "bootcount=", 10) || strstr(buf, " bootcount="))
		return 0;
	n = snprintf(buf + len, maxlen - len,
		     " bootcount=0x%lx ramoops.mem_address=0x%lx ramoops.mem_size=0x%x",
		     fy_bootcount_word(), fy_keep_base(), FY_KEEP_RAMOOPS_SIZE);
	if (n >= maxlen - len) {
		buf[len] = '\0';
		printf("bootcount: no room on the command line, dropped\n");
		bootcount_store(0);
	}
	return 0;
}
#endif

#ifdef CONFIG_DISPLAY_CPUINFO
int print_cpuinfo(void)
{
	printf("CPU:   Molchip FY01 at %lu MHz, booted from %s\n",
	       gd->arch.timer_rate_hz / 1000000,
	       readl(FY_STRAP) & FY_STRAP_NAND ? "NAND" : "NOR");
	return 0;
}
#endif

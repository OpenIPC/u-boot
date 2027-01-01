// SPDX-License-Identifier: GPL-2.0+
/*
 * Anyka AK39: clocks, timer, reset and DRAM size.
 */

#include <common.h>
#include <cpu_func.h>
#include <init.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <asm/arch/anyka.h>

DECLARE_GLOBAL_DATA_PTR;

#ifdef CONFIG_AK39_AV100
unsigned long ak_pll2_clk(void)
{
	u32 reg = readl(AK_SYS_PLL2);

	return AK_AV100_XTAL_HZ / 1000 * (AK_PLL2_F(reg) + 1) /
	       (AK_PLL2_R(reg) + 1) / (AK_PLL2_OD(reg) + 1) * 1000;
}

/* GCLK, the vendor U-Boot's get_asic_freq() */
unsigned long ak_asic_clk(void)
{
	return ak_pll2_clk() / 2 / (AK_PLL2_GDIV(readl(AK_SYS_PLL2)) + 1);
}

/*
 * What arch_cpu_init() did with PLL2, for print_cpuinfo() to report once
 * there is a console. Not 0, so that it lives in .data: it is written
 * before relocation, when .bss is not cleared yet.
 */
enum { PLL2_SET = 1, PLL2_BUSY, PLL2_STUCK };
static int pll2_state = PLL2_SET;

static bool ak_pll2_adjust_done(void)
{
	int spins = 1000000;

	while ((readl(AK_SYS_PLL1) & AK_PLL1_PLL2_ADJ) && --spins)
		;
	return spins;
}

/*
 * PLL2 to 400 MHz and GCLK to 200 MHz, as the vendor U-Boot's fixed-clk
 * driver does from its device tree, and the vendor kernel again from its
 * own: wait for an earlier change to be taken, write the new values, set
 * the bandwidth, then ask for the change (PLL1 bit 28, which clears when
 * it is done). The boot header leaves PLL2 alone.
 *
 * There is no console yet, and failing here would stop the board
 * silently: a change still pending is left alone (the UART and SPI
 * dividers follow the PLL2 word, which then still holds the clock in
 * use), and either case is reported by print_cpuinfo().
 */
static int ak_soc_init(void)
{
	/*
	 * GPIO retention is on out of reset. With it the pads ignore GPIO
	 * writes: on the HVT3610S3 the PHY reset pulse on GPIO 71 never
	 * reached the PHY, which then never answered on MDIO. The vendor
	 * kernel and U-Boots clear it in their pinctrl probe.
	 */
	clrbits_le32(AK_SYS_GPIO_RETENTION, AK_GPIO_RETENTION_EN);

	if (!ak_pll2_adjust_done()) {
		pll2_state = PLL2_BUSY;
		return 0;
	}
	if ((readl(AK_SYS_PLL2) & AK_PLL2_CFG_MASK) ==
	    (AK_AV100_PLL2 & AK_PLL2_CFG_MASK))
		return 0;
	writel(AK_AV100_PLL2, AK_SYS_PLL2);
	clrsetbits_le32(AK_SYS_PLL_BW, 0xfff, AK_AV100_PLL_BW);
	setbits_le32(AK_SYS_PLL1, AK_PLL1_PLL2_ADJ);
	if (!ak_pll2_adjust_done())
		pll2_state = PLL2_STUCK;
	return 0;
}
#else
unsigned long ak_asic_clk(void)
{
	u32 reg = readl(AK_SYS_ASIC_PLL);
	unsigned int m = reg & 0xff;
	unsigned int n = (reg >> 8) & 0xf;
	unsigned int od = (reg >> 12) & 0x3;
	unsigned int div = (reg >> 17) & 0x7;
	unsigned long clk;

	if (!n)
		return 0;
	clk = AK_XTAL_HZ / 1000000 * m / (n << od);
	clk >>= div ? div : 1;
	if (reg & BIT(24))
		clk >>= 1;
	return clk * 1000000;
}
#endif

#if defined(CONFIG_AK39_EV200) || defined(CONFIG_AK39_EV330)
/*
 * The ASIC PLL: ASIC (peripheral) 100 MHz, as the vendor U-Boots of both and
 * the EV200 U-Boot port set it before anything else.
 * Out of reset it gives 60 MHz. Bit 28 of the CPU PLL register applies it.
 */
static int ak_soc_init(void)
{
	int spins = 1000000;

	writel(AK_ASIC_PLL_100M, AK_SYS_ASIC_PLL);
	setbits_le32(AK_SYS_CPU_PLL, AK_PLL_APPLY);
	while ((readl(AK_SYS_CPU_PLL) & AK_PLL_APPLY) && --spins)
		;
	return 0;
}
#elif !defined(CONFIG_AK39_AV100)
static int ak_soc_init(void)
{
	return 0;
}
#endif

/*
 * Stop the watchdog first thing, as the AV100 SDK, the EV300L camera's and
 * the EV330's vendor U-Boots do in board_init_f() ("close watchdog": CFG2 =
 * key only). On the EV300L and AV100 it runs out of reset; left running, it
 * resets the part from U-Boot or from Linux, whose ak_top_wdt only starts
 * and feeds it once /dev/watchdog is opened. The EV200 and EV300 vendor
 * U-Boots leave it alone; stopping a stopped watchdog does no harm.
 */
int arch_cpu_init(void)
{
	writel(AK_WDT_CFG2_KEY, AK_SYS_WDT_CFG2);
	ak_write_sync();
#ifdef CONFIG_AK39_AV130
	writel(0, AK_SYS_CLK_GATE);
	writel(0, AK_SYS_SOFT_RST);
	ak_write_sync();
#endif
	return ak_soc_init();
}

#ifdef CONFIG_AK39_AV130
int timer_init(void)
{
	writel(0, AK_AV130_TIMER_CTRL);
	writel(0, AK_AV130_TIMER_INT_EN);
	writel(1, AK_AV130_TIMER_DIV);
	writel(0xffffffff, AK_AV130_TIMER_LOAD);
	writel(AK_AV130_TIMER_EN | AK_AV130_TIMER_RELOAD, AK_AV130_TIMER_CTRL);
	gd->timebase_h = 0;
	gd->timebase_l = 0;
	return 0;
}

unsigned long notrace timer_read_counter(void)
{
	return ~readl(AK_AV130_TIMER_VALUE);
}

void board_quiesce_devices(void)
{
	writel(0, AK_AV130_TIMER_CTRL);
}
#else
/*
 * Timer 1, free running from 0xffffffff at the crystal rate. The count is
 * read back through CTRL1 while READ_SEL is set.
 */
int timer_init(void)
{
	writel(0xffffffff, AK_SYS_TIMER1_CTRL1);
	writel(AK_TIMER_EN | AK_TIMER_FEED, AK_SYS_TIMER1_CTRL2);
	gd->timebase_h = 0;
	gd->timebase_l = 0;
	return 0;
}

unsigned long notrace timer_read_counter(void)
{
	u32 ctrl = readl(AK_SYS_TIMER1_CTRL2) & ~AK_TIMER_FEED;
	u32 count;

	writel(ctrl | AK_TIMER_READ_SEL, AK_SYS_TIMER1_CTRL2);
	count = readl(AK_SYS_TIMER1_CTRL1);
	writel(ctrl & ~AK_TIMER_READ_SEL, AK_SYS_TIMER1_CTRL2);
	return ~count;
}

/*
 * Stop the tick before Linux. This timer (0x080000B4/B8, timer 0 to the
 * kernel) is also PWM0's counter, and Linux, which ticks on timers 1 and 7,
 * never stops it. The vendor's ak_pwm_char refuses a timer it finds
 * enabled ("timer/pwm0 is used"), which on the AK3918EV300L takes PWM0
 * away from the ISP that alternates two sensors behind a MIPI switch with
 * it (OpenIPC/u-boot#162). U-Boot waits on nothing after this.
 */
void board_quiesce_devices(void)
{
	writel(0, AK_SYS_TIMER1_CTRL2);
}
#endif

/*
 * The watchdog, armed the way the vendor U-Boots do it: an 8 s count,
 * enable, enable and feed; then again with a count of 1, which is what
 * resets the part at once. A single write of count 1 with enable and feed
 * hangs an AK3918EV200.
 */
static void ak_wdt_arm(u32 count)
{
	writel(AK_WDT_CFG1_KEY | count, AK_SYS_WDT_CFG1);
	ak_write_sync();
	writel(AK_WDT_CFG2_KEY | AK_WDT_EN, AK_SYS_WDT_CFG2);
	ak_write_sync();
	writel(AK_WDT_CFG2_KEY | AK_WDT_EN | AK_WDT_FEED, AK_SYS_WDT_CFG2);
	ak_write_sync();
}

void reset_cpu(void)
{
	ak_wdt_arm(AK_WDT_COUNT_8S);
	ak_wdt_arm(1);
	while (1)
		;
}

/*
 * The DDR2 die is in the package: its size is the part's. Probing past it
 * is not safe, as nothing is known to alias there.
 */
int dram_init(void)
{
	gd->ram_size = get_ram_size((long *)AK_DDR_BASE, PHYS_SDRAM_1_SIZE);
	return 0;
}

#ifdef CONFIG_DISPLAY_CPUINFO
int print_cpuinfo(void)
{
	printf("CPU:   Anyka %s (chip id %08x), ASIC %lu MHz\n",
	       CONFIG_PRODUCT_SOC, readl(AK_SYS_CHIP_ID),
	       ak_asic_clk() / 1000000);
#ifdef CONFIG_AK39_AV100
	if (pll2_state == PLL2_BUSY)
		printf("CPU:   PLL2 busy at boot, left as it was\n");
	else if (pll2_state == PLL2_STUCK)
		printf("CPU:   PLL2 change not acknowledged, clocks may be off\n");
#endif
	return 0;
}
#endif

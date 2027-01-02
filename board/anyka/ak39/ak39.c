// SPDX-License-Identifier: GPL-2.0+
/*
 * Anyka AK39 camera board, after the vendor U-Boot 2013.10
 * (board/anyka/ak3918/ak3918.c, drivers/net/ak_ethernet.c).
 */

#include <common.h>
#include <bootcount.h>
#include <bootm.h>
#include <env.h>
#include <init.h>
#include <net.h>
#include <netdev.h>
#include <openipc.h>
#include <phy.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <asm/arch/anyka.h>
#include <vsprintf.h>
#include <linux/delay.h>

DECLARE_GLOBAL_DATA_PTR;

int board_init(void)
{
	gd->bd->bi_boot_params = AK_DDR_BASE + 0x100;
	return 0;
}

int misc_init_r(void)
{
	return openipc_helper();
}

#ifndef CONFIG_AK39_EV200
/* The last 36 KiB of the DDR, past Linux's mem=: ramoops, then the boot counter */
#define AK_KEEP_SIZE		0x9000
#define AK_KEEP_RAMOOPS_SIZE	0x8000

static ulong ak_keep_base(void)
{
	return AK_DDR_BASE + gd->ram_size - AK_KEEP_SIZE;
}

static ulong ak_bootcount_word(void)
{
	return ak_keep_base() + AK_KEEP_RAMOOPS_SIZE;
}

void bootcount_store(ulong a)
{
	writel((CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000) | (a & 0xffff),
	       ak_bootcount_word());
}

ulong bootcount_load(void)
{
	u32 v = readl(ak_bootcount_word());

	if ((v & 0xffff0000) != (CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000))
		return 0;
	return v & 0xffff;
}

ulong board_get_usable_ram_top(ulong total_size)
{
	return min_t(ulong, gd->ram_top, ak_keep_base());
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

/* Linux stops short of the block (mem=), and is told where both parts are */
int board_fixup_cmdline(char *buf, int maxlen)
{
	ulong keep = ak_keep_base() - AK_DDR_BASE, mem;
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
		      ak_bootcount_word(), ak_keep_base(), AK_KEEP_RAMOOPS_SIZE);
	if (len - (ml ? old : 0) + ml + tl >= maxlen)
		goto drop;
	if (m && ml) {
		memmove(m + ml, e, strlen(e) + 1);
		memcpy(m, memarg, ml);
	} else if (!m) {
		strcat(buf, memarg);
	}
	strcat(buf, tail);
	return 0;
drop:
	printf("bootcount: no room on the command line, dropped\n");
	writel(0, ak_bootcount_word());
	return 0;
}
#endif

#if defined(CONFIG_ETH_DESIGNWARE) && defined(CONFIG_AK39_AV100)
/*
 * AV100 family (AV100, EV300L), after the AV100 SDK's ak_eth.c, its clock
 * driver and its device trees: RMII to an external PHY, the MAC clock out
 * (OPCLK1, 50 MHz) on pad 0.
 *
 * Pads 0-8 and 11, shared-pin CFG0 fields 26:0 and CFG1 5:3: OPCLK1 (0: 3),
 * RXER (1: 3), RXDV (2: 4), MDIO (3: 2), TXEN (4: 4), MDC (5: 3), RXD1
 * (6: 3), TXD0 (7: 3), TXD1 (8: 5), RXD0 (11: 5), the SDK's EVB and the
 * HVT3610S3 camera's ethernet_rmii pins alike. Input enabled; pull-up on
 * MDIO, pull-downs on the data pins, none on the clock (anyka,pull 0x10010,
 * 0x10011, 0x10200); the clock pad at
 * 8 mA and TXD0/TXD1 fast, as their pin groups say.
 */
#define AK_MAC_PINS0_CLR	0x7ffffff
#define AK_MAC_PINS0		(3 << 0 | 3 << 3 | 4 << 6 | 2 << 9 | 4 << 12 | \
				 3 << 15 | 3 << 18 | 3 << 21 | 5 << 24)
#define AK_MAC_PINS1_CLR	(0x7 << 3)
#define AK_MAC_PINS1		(5 << 3)
#define AK_MAC_PADS		(GENMASK(8, 0) | BIT(11))
#define AK_MAC_PULLS		(AK_MAC_PADS & ~BIT(0))
#define AK_MAC_PULLUPS		BIT(3)
#define AK_SYS_PAD_DRV0		(AK_SYSCTRL_BASE + 0x1a4)	/* 2 bits a pad */
#define AK_SYS_PAD_SLEW0	(AK_SYSCTRL_BASE + 0x1d0)	/* 0 = fast */

/*
 * MAC_OPCLK = PLL2 / (div + 1), SYSCTRL +0x18: enable (bit 8) with the
 * apply bit (9) clear, the divider in 5:0, then apply and wait.
 */
#define AK_SYS_MAC_OPCLK	(AK_SYSCTRL_BASE + 0x18)
#define AK_MAC_OPCLK_EN		BIT(8)
#define AK_MAC_OPCLK_APPLY	BIT(9)
/* AV130: the PLL in 7:6 (1 = PLL2), ready bits for it and for the divider */
#define AK_MAC_OPCLK_PLL_MASK	(0x3 << 6)
#define AK_MAC_OPCLK_PLL2	(0x1 << 6)
#define AK_MAC_OPCLK_SRC_READY	BIT(31)
#define AK_MAC_OPCLK_READY	BIT(30)
#define AK_MAC_SPEED_100	BIT(23)		/* in +0x14 */
#define AK_RST_MAC		BIT(13)

/* The GPIO function of the default PHY reset pads (function 0 each) */
static const struct {
	u8 gpio, cfg, shift;
} ak_gpio_pads[] = {
#ifdef CONFIG_AK39_AV130
	{ 24, 2, 12 }, { 57, 5, 21 },
#else
	{ 24, 2, 18 }, { 29, 3, 3 }, { 71, 8, 27 },
#endif
};

static void ak_gpio_mux(uint gpio)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(ak_gpio_pads); i++)
		if (ak_gpio_pads[i].gpio == gpio)
			clrbits_le32(AK_SYS_SHAREPIN_CFG(ak_gpio_pads[i].cfg),
				     0x7 << ak_gpio_pads[i].shift);
}

/*
 * The PHY reset (active low) is board wiring: GPIO 71 on the HVT3610S3,
 * 24 on the SDK's AV100N EVB, 29 on its AV100X EVB, 49, 55 or 57 on other
 * SDK boards. The default is OpenIPC's per SoC, from the board it stands
 * for; "phyreset=<gpio>" overrides it, "phyreset=none" (or -1) skips it.
 */
#if defined(CONFIG_TARGET_AK3918EV300L)
#define AK_AV100_PHY_RESET	71
#elif defined(CONFIG_TARGET_AK3918AV100X)
#define AK_AV100_PHY_RESET	29
#else
#define AK_AV100_PHY_RESET	24
#endif
static void ak_phy_reset(void)
{
	const char *s = env_get("phyreset");
	long gpio = AK_AV100_PHY_RESET;

	if (s)
		gpio = (*s >= '0' && *s <= '9') ? simple_strtol(s, NULL, 10) : -1;
	if (gpio < 0 || gpio > 104)
		return;
	ak_gpio_mux(gpio);
	setbits_le32(AK_GPIO_OUT(gpio), BIT(gpio % 32));
	setbits_le32(AK_GPIO_DIR(gpio), BIT(gpio % 32));
	mdelay(5);
	/*
	 * The timing of the HVT3610S3's own ak_eth.ko, which finds the PHY:
	 * 20 ms low, then 200 ms before the first MDIO access.
	 */
	clrbits_le32(AK_GPIO_OUT(gpio), BIT(gpio % 32));
	mdelay(20);
	setbits_le32(AK_GPIO_OUT(gpio), BIT(gpio % 32));
	mdelay(200);
}

#ifdef CONFIG_AK39_AV130
static int ak_mac_wait(u32 ready)
{
	int spins = 1000000;

	while (!(readl(AK_SYS_MAC_OPCLK) & ready))
		if (!--spins)
			return -ETIMEDOUT;
	return 0;
}

static int ak_mac_clock(uint div)
{
	int ret;

	clrsetbits_le32(AK_SYS_MAC_OPCLK, AK_MAC_OPCLK_PLL_MASK | 0x3f,
			AK_MAC_OPCLK_PLL2 | div);
	ret = ak_mac_wait(AK_MAC_OPCLK_SRC_READY);
	setbits_le32(AK_SYS_MAC_OPCLK, AK_MAC_OPCLK_APPLY);
	ret |= ak_mac_wait(AK_MAC_OPCLK_READY);
	setbits_le32(AK_SYS_MAC_OPCLK, AK_MAC_OPCLK_EN);
	return ret;
}
#else
static int ak_mac_clock(uint div)
{
	int spins = 1000000;

	clrbits_le32(AK_SYS_MAC_OPCLK, AK_MAC_OPCLK_APPLY);
	setbits_le32(AK_SYS_MAC_OPCLK, AK_MAC_OPCLK_EN);
	clrsetbits_le32(AK_SYS_MAC_OPCLK, 0x3f, div);
	setbits_le32(AK_SYS_MAC_OPCLK, AK_MAC_OPCLK_APPLY);
	while ((readl(AK_SYS_MAC_OPCLK) & AK_MAC_OPCLK_APPLY) && --spins)
		;
	return spins ? 0 : -ETIMEDOUT;
}
#endif

static void ak_eth_init(void)
{
	uint div = DIV_ROUND_UP(ak_pll2_clk(), 50000000) - 1;

	clrsetbits_le32(AK_SYS_SHAREPIN_CFG(0), AK_MAC_PINS0_CLR, AK_MAC_PINS0);
	clrsetbits_le32(AK_SYS_SHAREPIN_CFG(1), AK_MAC_PINS1_CLR, AK_MAC_PINS1);
	setbits_le32(AK_SYS_PAD_IE(0), AK_MAC_PADS);
	clrbits_le32(AK_SYS_PUPD_EN(0), BIT(0));
	setbits_le32(AK_SYS_PUPD_EN(0), AK_MAC_PULLS);
	/*
	 * PU_PD_SEL: 1 = pull-up (the vendor pinctrl drivers' "pullup"; in
	 * their anyka,pull words bit 0 set means pull-down).
	 */
	clrsetbits_le32(AK_SYS_PUPD_SEL(0), AK_MAC_PULLS & ~AK_MAC_PULLUPS,
			AK_MAC_PULLUPS);
	clrsetbits_le32(AK_SYS_PAD_DRV0, 0x3, 0x2);
	clrbits_le32(AK_SYS_PAD_SLEW0, BIT(7) | BIT(8));

	/* 100 Mbit/s, the 50 MHz RMII clock, the MAC's bus clock */
	setbits_le32(AK_SYS_MAC_CLK, AK_MAC_SPEED_100);
	if (ak_mac_clock(min(div, 0x3fU)))
		printf("ETH:   MAC clock divider not taken\n");
	clrbits_le32(AK_SYS_CLK_GATE, AK_CLK_MAC);
	/*
	 * Only release the MAC reset, never assert it: the SDK's ak_eth.c
	 * says that on this generation a MAC reset after the first release
	 * also resets the DDR controller (the MAC's DMA buffer is not fully
	 * reset and its FIFO pointers go wrong). The DesignWare driver's own
	 * DMA soft reset is enough.
	 */
	clrbits_le32(AK_SYS_SOFT_RST, AK_RST_MAC);

	ak_phy_reset();
}

int board_eth_init(struct bd_info *bis)
{
	ak_eth_init();
	return designware_initialize(AK_GMAC_BASE, PHY_INTERFACE_MODE_RMII);
}
#elif defined(CONFIG_ETH_DESIGNWARE)
/*
 * What the vendor U-Boots do before their GMAC driver runs: the MAC pins,
 * the PHY clock out on GPIO 47, the MAC clock, a MAC reset.
 *
 * - EV300 (SDK, and the same shared-pin layout on the EV330): RMII, the
 *   PHY clock 50 MHz, and a PHY reset pulse on GPIO 0. The EV330's vendor
 *   U-Boots turn the 50 MHz on with bit 28 and leave bit 16 alone.
 * - EV200 (the V380E2 camera's U-Boot, traced): MII, 25 MHz, no PHY reset.
 *   Its shared-pin register 0 is one bit narrower at the bottom, so GPIO
 *   47's field is bits 10:9 (the 4.4 kernel port's pinctrl table agrees);
 *   the MAC pins, GPIO 10-24 in shared-pin register 2, are the EV300's.
 */
#ifdef CONFIG_AK39_EV200
#define AK_ETH_MODE		PHY_INTERFACE_MODE_MII
#define AK_GPIO47_SHIFT		9
#define AK_MAC_PINS		0x575f5a5	/* MII */
#define AK_MAC_CLK_SET		(BIT(23) | BIT(22) | BIT(18) | BIT(16))
#define AK_MAC_CLK_CLR		BIT(15)
#else
#define AK_ETH_MODE		PHY_INTERFACE_MODE_RMII
#define AK_GPIO47_SHIFT		10
#define AK_MAC_PINS		0x1450525	/* RMII */
#ifdef CONFIG_AK39_EV330
#define AK_MAC_CLK_SET		(BIT(28) | BIT(23) | BIT(21) | BIT(18))
#else
#define AK_MAC_CLK_SET		(BIT(23) | BIT(21) | BIT(18) | BIT(16))
#endif
#define AK_MAC_CLK_CLR		BIT(22)
#endif

#define AK_RST_MAC		BIT(13)

static void ak_eth_init(void)
{
	int i;

	clrsetbits_le32(AK_SYS_SHAREPIN0, 0x3 << AK_GPIO47_SHIFT,
			0x1 << AK_GPIO47_SHIFT);
	clrsetbits_le32(AK_SYS_SHAREPIN2, 0x0fffffff, AK_MAC_PINS);
	/* GPIO 12, the PHY interrupt, an input */
	clrbits_le32(AK_SYS_SHAREPIN2, BIT(4));
	clrbits_le32(AK_GPIO_DIR(12), BIT(12));
	/* No pull-down on GPIO 47, the clock out */
	setbits_le32(AK_SYS_PULL0, BIT(8));

	/* 100 Mbit/s, the PHY clock from the PLL */
	clrsetbits_le32(AK_SYS_MAC_CLK, AK_MAC_CLK_CLR, AK_MAC_CLK_SET);
	clrbits_le32(AK_SYS_CLK_GATE, AK_CLK_MAC);
	/* The vendor toggles the clock source select, "at least twice" */
	for (i = 0; i < 6; i++) {
		setbits_le32(AK_SYS_MAC_CLK, BIT(20));
		clrbits_le32(AK_SYS_MAC_CLK, BIT(20));
	}

	setbits_le32(AK_SYS_SOFT_RST, AK_RST_MAC);
	mdelay(5);
	clrbits_le32(AK_SYS_SOFT_RST, AK_RST_MAC);

#ifndef CONFIG_AK39_EV200
	/* PHY reset on GPIO 0 */
	clrbits_le32(AK_SYS_SHAREPIN0, 0x3);
	setbits_le32(AK_GPIO_DIR(0), BIT(0));
	setbits_le32(AK_GPIO_OUT(0), BIT(0));
	mdelay(5);
	clrbits_le32(AK_GPIO_OUT(0), BIT(0));
	mdelay(25);
	setbits_le32(AK_GPIO_OUT(0), BIT(0));
	mdelay(5);
#endif
}

int board_eth_init(struct bd_info *bis)
{
	ak_eth_init();
	return designware_initialize(AK_GMAC_BASE, AK_ETH_MODE);
}
#endif

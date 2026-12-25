/*
 * Board init for Hi3518EV100 (ARM926EJS).
 */

#include <config.h>
#include <openipc.h>
#include <common.h>
#include <asm/io.h>
#include <asm/global_data.h>
#include <asm/arch/platform.h>
#include <asm/mach-types.h>
#include <env.h>
#include <netdev.h>
#include <hicpu_common.h>
#include <malloc.h>
#include <time.h>
#include <linux/delay.h>

static int boot_media = BOOT_MEDIA_UNKNOWN;

int get_boot_media(void)
{
	return boot_media;
}

int get_text_base(void)
{
	return CONFIG_SYS_TEXT_BASE;
}

static void boot_flag_init(void)
{
	unsigned long ret;

	/* SCTL SYSSTAT bit5: 0 - SPI flash, 1 - NAND */
	ret = (readl(REG_BASE_SCTL + REG_SYSSTAT) >> 5) & 0x1;

	switch (ret) {
	case 0x0:
		boot_media = BOOT_MEDIA_SPIFLASH;
		break;
	case 0x1:
		boot_media = BOOT_MEDIA_NAND;
		break;
	default:
		boot_media = BOOT_MEDIA_UNKNOWN;
		break;
	}
}

#ifdef CONFIG_USB_OHCI_HCD
#define PERI_CRG46		(CRG_REG_BASE + 0xb8)
#define USB_CKEN		(1 << 7)
#define USB_CTRL_UTMI0_REG	(1 << 5)
#define USB_CTRL_HUB_REG	(1 << 4)
#define USBPHY_PORT0_TREQ	(1 << 2)
#define USBPHY_REQ		(1 << 1)
#define USB_AHB_SRST_REQ	(1 << 0)
#define PERI_USB		(REG_BASE_SCTL + 0x80)
#define WORDINTERFACE		(1 << 0)
#define ULPI_BYPASS_EN		(1 << 3)
#define SS_BURST16_EN		(1 << 9)
#define USBOVR_P_CTRL		(1 << 17)
#define PERI1_USB		(REG_BASE_SCTL + 0x84)
#define USBPHY_SHUTDOWN		(1 << 22)

int board_usb_init(int index, enum usb_init_type init)
{
	unsigned int reg;

	reg = readl(PERI1_USB);
	reg &= ~USBPHY_SHUTDOWN;
	writel(reg, PERI1_USB);

	reg = readl(PERI_CRG46);
	reg |= USB_CKEN;
	reg &= ~(USB_CTRL_UTMI0_REG | USB_CTRL_HUB_REG |
		 USBPHY_PORT0_TREQ | USBPHY_REQ | USB_AHB_SRST_REQ);
	writel(reg, PERI_CRG46);
	udelay(10);

	reg = readl(PERI_USB);
	reg |= ULPI_BYPASS_EN;
	reg &= ~(WORDINTERFACE | SS_BURST16_EN | USBOVR_P_CTRL);
	writel(reg, PERI_USB);
	udelay(10);

	return 0;
}
#endif

int board_eth_init(struct bd_info *bis)
{
	int rc = 0;

#ifdef CONFIG_NET_HISFV300
	rc = hieth_initialize(bis);
#endif
	return rc;
}

int board_early_init_f(void)
{
	return 0;
}

void reset_cpu(ulong addr)
{
	writel(0x2, REG_BASE_SCTL + REG_SC_SYSRES);
	while (1)
		;
}

int board_init(void)
{
	DECLARE_GLOBAL_DATA_PTR;

	gd->bd->bi_arch_number = MACH_TYPE_HI3518EV100;
	gd->bd->bi_boot_params = CFG_BOOT_PARAMS;

	boot_flag_init();

	return 0;
}

#define MUX_MII_TXCK		0x200f005c
#define MII_TXCK		1
#define RMII_CLK		3
#define MUX_EPHY_CLK		0x200f0070
#define GPIO1_3			0
#define EPHY_CLK		1
#define PERI_CRG51		0x200300cc
#define ETH_CKEN		(1 << 1)
#define ETH_RMII		(1 << 3)
#define GPIO_DIR		0x400
#define PHY_RESET_MS		20

static void phy_reset_pin(ulong base, int bit)
{
	writel(readl(base + GPIO_DIR) | (1 << bit), base + GPIO_DIR);
	writel(0, base + (4 << bit));
	mdelay(PHY_RESET_MS);
	writel(1 << bit, base + (4 << bit));
}

static void phy_pins(bool rmii, bool ephy_clk)
{
	writel(rmii ? RMII_CLK : MII_TXCK, MUX_MII_TXCK);
	writel(ephy_clk ? EPHY_CLK : GPIO1_3, MUX_EPHY_CLK);
	writel(ETH_CKEN | (rmii ? ETH_RMII : 0), PERI_CRG51);
}

static void phy_select(bool rmii, bool ephy_clk)
{
	phy_pins(rmii, ephy_clk);
	if (ephy_clk)
		phy_reset_pin(GPIO0_REG_BASE, 5);
	else
		phy_reset_pin(GPIO1_REG_BASE, 3);
}

static void phy_detect(void)
{
	static const struct {
		bool rmii;
		bool ephy_clk;
	} variants[] = {
		{ true, true }, { true, false }, { false, true }, { false, false },
	};
	const u32 txck = readl(MUX_MII_TXCK);
	const u32 ephy = readl(MUX_EPHY_CLK);
	const u32 crg = readl(PERI_CRG51);
	const char *extras = env_get("extras");
	const char *mode = extras ? strstr(extras, "hieth.mdioifu=") : NULL;
	ulong start = get_timer(0);
	int i, addr = -1, best = -1;
	bool works = false;
	char *args;
	u32 id = 0;

	for (i = 0; i < ARRAY_SIZE(variants) && !works; i++) {
		int at;

		if (mode && variants[i].rmii != (mode[14] == '1'))
			continue;
		phy_select(variants[i].rmii, variants[i].ephy_clk);
		at = hieth_phy_probe(variants[i].rmii, &id, &works);
		if (at >= 0 && (works || best < 0)) {
			best = i;
			addr = at;
		}
	}

	if (best < 0) {
		writel(txck, MUX_MII_TXCK);
		writel(ephy, MUX_EPHY_CLK);
		writel(crg, PERI_CRG51);
		printf("PHY:   not found (%lu ms)\n", get_timer(start));
		return;
	}
	if (!works)
		phy_select(variants[best].rmii, variants[best].ephy_clk);
	hieth_phy_use(addr, variants[best].rmii);

	printf("PHY:   %08x at %d, %s%s, reset %s (%lu ms)\n", id, addr,
	       variants[best].rmii ? "rmii" : "mii", works ? "" : " (not verified)",
	       variants[best].ephy_clk ? "gpio0_5" : "gpio1_3", get_timer(start));
	printf("       to skip the search: setenv mdio_intf %s; setenv phyaddru %d; setenv phyreset %s; saveenv\n",
	       variants[best].rmii ? "rmii" : "mii", addr,
	       variants[best].ephy_clk ? "gpio0_5" : "gpio1_3");

	if (extras && strstr(extras, "hieth."))
		return;
	i = (extras ? strlen(extras) : 0) + 100;
	args = malloc(i);
	if (!args)
		return;
	snprintf(args, i,
		 "%s%shieth.mdioifu=%d hieth.mdioifd=%d hieth.phyaddru=%d hieth.phyaddrd=%d",
		 extras ? extras : "", extras ? " " : "", variants[best].rmii,
		 variants[best].rmii, addr, (addr + 1) % 32);
	env_set("extras", args);
	free(args);
}

static void do_phy_init(void)
{
	char *mdio_intf = env_get("mdio_intf");
	char *phyreset = env_get("phyreset");
	bool rmii;

	if (!mdio_intf) {
		phy_detect();
		return;
	}

	printf("PHY Init... ");
	rmii = !strncmp(mdio_intf, "rmii", 4);
	if (!rmii && strncmp(mdio_intf, "mii", 3))
		return;
	if (phyreset && !strcmp(phyreset, "gpio0_5"))
		phy_select(rmii, true);
	else if (phyreset && !strcmp(phyreset, "gpio1_3"))
		phy_select(rmii, false);
	else
		phy_pins(rmii, false);
	printf("%s\n", rmii ? "rmii" : "mii");
}

int misc_init_r(void)
{
	/* before the scan: a split image clears it, so bootm checks its CRC */
	env_set("verify", "n");
	openipc_helper();
	do_phy_init();

	return 0;
}

int dram_init(void)
{
	DECLARE_GLOBAL_DATA_PTR;

	gd->ram_size = openipc_ram_size();
	gd->bd->bi_dram[0].start = PHYS_SDRAM_1;
	gd->bd->bi_dram[0].size = gd->ram_size;

	return 0;
}

int timer_init(void)
{
	/* enable the reference clock */
	writel(readl(REG_BASE_SCTL + REG_SC_CTRL) | (1 << 16) | (1 << 18) |
	       (1 << 20), REG_BASE_SCTL + REG_SC_CTRL);

	writel(0, CFG_TIMERBASE + REG_TIMER_CONTROL);
	writel(~0, CFG_TIMERBASE + REG_TIMER_RELOAD);
	/* 32 bit, periodic, 256 divider */
	writel(CFG_TIMER_CTRL, CFG_TIMERBASE + REG_TIMER_CONTROL);

	return 0;
}

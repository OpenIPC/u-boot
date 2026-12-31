// SPDX-License-Identifier: GPL-2.0+
/*
 * Fullhan camera boards, after the vendor U-Boots 2010.06 (board/Fullhan/
 * fh*_devboard, drivers/net/fh_gmac*, drivers/mmc/fh_mmc*).
 *
 * The pads U-Boot itself uses are set here; the kernels apply their own
 * pin and clock set-up from their board files.
 */

#include <common.h>
#include <bootcount.h>
#include <console.h>
#include <dwmmc.h>
#include <env.h>
#include <init.h>
#include <miiphy.h>
#include <mmc.h>
#include <net.h>
#include <netdev.h>
#include <openipc.h>
#include <phy.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <asm/arch/fullhan.h>
#include <linux/delay.h>
#include <linux/sizes.h>

DECLARE_GLOBAL_DATA_PTR;

struct fh_pad {
	u8 pad;
	u32 val;
	u32 mask;
};

/*
 * Pad words: function in 27:24, pulls 20 and 16, input enable 12, Schmitt
 * trigger 8, drive 6:4, output enable 28. The values are the words the
 * vendor pinctrl leaves for UART0, the flash and SD0 (and RMII, for an
 * external PHY), and only the fields it writes are written: the V200 one
 * sets output enable, the older ones keep it as it is, and all keep slew
 * (bit 0) and 1.8 V (bit 7).
 */
#if defined(CONFIG_FULLHAN_V200) || defined(CONFIG_FULLHAN_865X) || \
	defined(CONFIG_FULLHAN_V201)
#define FH_PAD_FIELDS	0x1f111170
#else
#define FH_PAD_FIELDS	0x0f111170
#endif
#define PAD(n, v)	{ n, v, FH_PAD_FIELDS }
#define PAD_FUNC(n, f)	{ n, (f) << 24 | BIT(12), 0x0f000000 | BIT(12) }

static const struct fh_pad fh_pads[] = {
#if defined(CONFIG_FULLHAN_V200) || defined(CONFIG_FULLHAN_865X)
	PAD(3, 0x10001100), PAD(4, 0x10001100),		/* UART0 TX, RX */
	PAD(42, 0x10001140),				/* SSI0 CLK */
	PAD(43, 0x11001120),				/* GPIO6: flash CS */
	PAD(44, 0x10001140), PAD(45, 0x10001140),	/* SSI0 TXD, RXD */
	PAD(46, 0x10001140), PAD(47, 0x10001140),	/* SSI0 D2, D3 */
	PAD(52, 0x10001120),				/* SD0 CD */
	PAD(53, 0x10001130),				/* SD0 CLK */
	PAD(54, 0x10001120), PAD(55, 0x10001120),	/* SD0 CMD, D0 */
	PAD(56, 0x10001120), PAD(57, 0x10001120),	/* SD0 D1, D2 */
	PAD(58, 0x10001120),				/* SD0 D3 */
#elif defined(CONFIG_FULLHAN_V201)
	PAD(3, 0x10001130), PAD(4, 0x10101100),		/* UART0 TX, RX */
	PAD(25, 0x10101140),				/* SSI0 CLK */
	PAD(26, 0x11101130),				/* GPIO6: flash CS */
	PAD(27, 0x10101130), PAD(28, 0x10101130),	/* SSI0 TXD, RXD */
#ifdef CONFIG_TARGET_FH8626V200
	PAD(29, 0x10001130), PAD(30, 0x10001130),	/* SSI0 D2, D3 */
#endif
	PAD(31, 0x10001100),				/* SD0 CD */
	PAD(32, 0x10001130),				/* SD0 CLK */
	PAD(33, 0x10001130), PAD(34, 0x10001130),	/* SD0 CMD, D0 */
	PAD(35, 0x10001130), PAD(36, 0x10001130),	/* SD0 D1, D2 */
	PAD(37, 0x10001130),				/* SD0 D3 */
	PAD(40, 0x12001130),				/* ETH_LINK_ACT */
#elif defined(CONFIG_FULLHAN_V100)
	PAD(50, 0x00101130), PAD(51, 0x00101130),	/* UART0 RX, TX */
	PAD(56, 0x00001130), PAD(57, 0x00101130),	/* SSI0 CLK, TXD */
	PAD(58, 0x01101130),				/* GPIO54: flash CS */
	PAD(60, 0x00101130),				/* SSI0 RXD */
	PAD(15, 0x00101130), PAD(16, 0x00001130),	/* RMII CLK, REF_CLK */
	PAD(17, 0x00101130), PAD(18, 0x00101130),	/* MDC, MDIO */
	PAD(22, 0x00101130), PAD(23, 0x00101130),	/* RXD0, RXD1 */
	PAD(26, 0x00101130),				/* RXDV */
	PAD(28, 0x00101130), PAD(29, 0x00101130),	/* TXD0, TXD1 */
	PAD(32, 0x00101130),				/* TXEN */
	PAD(46, 0x00001130),				/* GPIO11: PHY reset */
	PAD(61, 0x00101130), PAD(63, 0x00001130),	/* SD0 CD, CLK */
	PAD(64, 0x00101130), PAD(65, 0x00101130),	/* SD0 CMD, D0 */
	PAD(66, 0x00101130), PAD(67, 0x00101130),	/* SD0 D1, D2 */
	PAD(68, 0x00101130),				/* SD0 D3 */
#elif defined(CONFIG_FULLHAN_8626)
	PAD(50, 0x00011100), PAD(51, 0x00011100),	/* UART0 RX, TX */
	PAD(56, 0x00001140), PAD(57, 0x00001100),	/* SSI0 CLK, TXD */
	PAD(58, 0x01011100),				/* GPIO54: flash CS */
	PAD(60, 0x00011100),				/* SSI0 RXD */
	PAD(15, 0x00011140), PAD(16, 0x00001140),	/* RMII CLK, REF_CLK */
	PAD(17, 0x00011140), PAD(18, 0x00001100),	/* MDC, MDIO */
	PAD(22, 0x00011100), PAD(23, 0x00011100),	/* RXD0, RXD1 */
	PAD(26, 0x00011100),				/* RXDV */
	PAD(28, 0x00001100), PAD(29, 0x00001100),	/* TXD0, TXD1 */
	PAD(32, 0x00001100),				/* TXEN */
	PAD(46, 0x01001100),				/* GPIO11: PHY reset */
	PAD(61, 0x00011100), PAD(63, 0x00001140),	/* SD0 CD, CLK */
	PAD(64, 0x00011100), PAD(65, 0x00011100),	/* SD0 CMD, D0 */
#elif defined(CONFIG_FULLHAN_8632)
	/* Only the functions: the pulls stay as they are */
	PAD_FUNC(58, 1),				/* GPIO54: flash CS */
	PAD_FUNC(37, 1),				/* GPIO2: PHY reset */
	PAD_FUNC(40, 1),				/* GPIO5: SD0 power */
	{ 59, 0x03001000, 0xffffffff },			/* AC_MCLK: RMII clock */
	PAD_FUNC(15, 0), PAD_FUNC(16, 0), PAD_FUNC(17, 0),	/* RMII */
	PAD_FUNC(18, 0), PAD_FUNC(21, 0), PAD_FUNC(22, 0),
	PAD_FUNC(23, 0), PAD_FUNC(26, 0), PAD_FUNC(27, 0),
	PAD_FUNC(28, 0), PAD_FUNC(29, 0), PAD_FUNC(32, 0),
	PAD_FUNC(61, 0), PAD_FUNC(63, 0), PAD_FUNC(64, 0),	/* SD0 */
	PAD_FUNC(65, 0),
#endif
};

static void fh_pinmux_init(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(fh_pads); i++)
		fh_pmu_update(FH_PMU_PAD(fh_pads[i].pad), fh_pads[i].mask,
			      fh_pads[i].val);
}

#if defined(CONFIG_FULLHAN_V200) || defined(CONFIG_FULLHAN_865X) || \
	defined(CONFIG_FULLHAN_V201)
/* PMU words the vendor ramboot fills for the kernel, each behind its bit in 0x32C */
#define FH_PMU_SLOT_WE		(FH_PMU_BASE + 0x32C)
#define FH_PMU_DDR_SIZE		(FH_PMU_BASE + 0x334)
#define FH_PMU_CHIP_INFO	(FH_PMU_BASE + 0x33C)
#define FH_PMU_EPHY_PARAM	(FH_PMU_BASE + 0x340)	/* trim, from eFuse */
#define FH_PMU_RTC_PARAM	(FH_PMU_BASE + 0x344)
#define FH_PMU_RTC_PARAM2	(FH_PMU_BASE + 0x348)
#define FH_PMU_EFUSE_364	(FH_PMU_BASE + 0x364)

#define FH_EFUSE_BASE		0xF1600000
#define FH_EFUSE_CMD		(FH_EFUSE_BASE + 0x00)
#define FH_EFUSE_KEY		(FH_EFUSE_BASE + 0x08)
#define FH_EFUSE_DOUT		(FH_EFUSE_BASE + 0x28)
#define FH_EFUSE_STATUS		(FH_EFUSE_BASE + 0x2C)
#define FH_EFUSE_MATCH_KEY	0x92FC0025

#define FH_ROM_V210_ADDR	0xBFF4
#define FH_ROM_V210_MAGIC	0x21032501

static void fh_pmu_slot(ulong reg, u32 we, u32 val)
{
	if (readl(reg))
		return;
	writel(we, FH_PMU_SLOT_WE);
	writel(val, reg);
	writel(0, FH_PMU_SLOT_WE);
}

#ifndef CONFIG_FULLHAN_V201
static int fh_efuse_wait(int bit)
{
	int i;

	for (i = 0; i < 1000; i++) {
		if (readl(FH_EFUSE_STATUS) & BIT(bit))
			return 0;
		udelay(1);
	}
	return -ETIMEDOUT;
}

static int fh_efuse_byte(int entry)
{
	int v = -1;

	writel(FH_EFUSE_MATCH_KEY, FH_EFUSE_KEY);
	writel(1, FH_EFUSE_CMD);
	if (!fh_efuse_wait(1)) {
		writel(entry << 4 | 3, FH_EFUSE_CMD);
		if (!fh_efuse_wait(3))
			v = readl(FH_EFUSE_DOUT) & 0xff;
	}
	writel(0, FH_EFUSE_KEY);
	return v;
}
#endif

static u32 fh_chip_info(void)
{
#ifdef CONFIG_FULLHAN_V200
	u32 info = readl(FH_ROM_V210_ADDR) == FH_ROM_V210_MAGIC ? 2 : 1;

	switch (readl(FH_PMU_PACKAGE_ID) & 0xf) {
	case 0x3:
		return info | 0x300000;
	case 0x7:
		return info | 0x410000;
	case 0xa:
		return info | 0x200000;
	case 0xb:
		return info | 0x100000;
	case 0xd: case 0xe: case 0xf:
		return info;
	}
	return 0;
#elif defined(CONFIG_TARGET_FH8852V201)
	return 0x3;
#elif defined(CONFIG_TARGET_FH8626V200)
	return 0x20003;
#elif defined(CONFIG_TARGET_FH8652)
	return 0xc;
#elif defined(CONFIG_TARGET_FH8656)
	return 0x8;
#else
	return 0x4;
#endif
}

static void fh_pmu_slots_init(void)
{
#ifndef CONFIG_FULLHAN_V201
	int lo = fh_efuse_byte(60), hi = fh_efuse_byte(61), phy = fh_efuse_byte(62);
#endif
	u32 info = fh_chip_info();

#ifndef CONFIG_FULLHAN_V201
	if (phy >= 0) {
		fh_pmu_slot(FH_PMU_EPHY_PARAM, BIT(4), phy & 0x1f);
		fh_pmu_slot(FH_PMU_EFUSE_364, BIT(13), (phy >> 5) & 7);
	}
	if (lo >= 0 && hi >= 0) {
		fh_pmu_slot(FH_PMU_RTC_PARAM, BIT(5), lo | hi << 8);
		fh_pmu_slot(FH_PMU_RTC_PARAM2, BIT(6), lo | hi << 8);
	}
#endif
	if (info)
		fh_pmu_slot(FH_PMU_CHIP_INFO, BIT(3), info);
	fh_pmu_slot(FH_PMU_DDR_SIZE, BIT(1), gd->ram_size >> 17);
}
#endif

int board_init(void)
{
	gd->bd->bi_boot_params = FH_DDR_BASE + 0x100;
	fh_pinmux_init();
#if defined(CONFIG_FULLHAN_V200) || defined(CONFIG_FULLHAN_865X) || \
	defined(CONFIG_FULLHAN_V201)
	fh_pmu_slots_init();
#endif
	return 0;
}

/*
 * The boot counter: one word, the magic's upper half and the count
 * (drivers/bootcount). The firmware clears it once it is up
 * (bootcount-clear, through /dev/mem), at the address the kernel command
 * line names, bootcount=0x<addr>: these kernels have no device tree to name
 * it. Neither U-Boot nor the firmware may have the word for anything else,
 * so it is outside the kernel's memory (mem=), the media pool OpenIPC's
 * load_fullhan lays out above it, the ARC's memory at the top of the DDR,
 * and U-Boot's own (board_get_usable_ram_top()):
 *
 * - FH885xV200: the pool ends a megabyte short of the DDR's end, whatever
 *   mem= is, and the ARC's firmware, its sysinfo and its audio buffers are
 *   in the top 512 KiB (xbus_rpc loads it at 0xBFF80000, the DDR's alias).
 *   The firmware refers to nothing in the half megabyte between: the word
 *   is 256 KiB into it.
 * - FH865x runs V200's ARC firmware, and its load_fullhan lays the pool out
 *   as V200's does (OpenIPC/firmware#3159; before that a fixed 32M pool at
 *   0xA2000000 ran to the end of a 64 MB FH8652's DDR): the word is where
 *   V200's is.
 * - FH885x V100 and FH8632: the ARC takes the top 2 MB, its 64 KiB ring at
 *   the bottom, its firmware in the top megabyte and 64 KiB of its own
 *   just below that. The word is 512 KiB into the 2 MB.
 * - FH8626V100: its device tree reserves CONFIG_SYS_BOOTCOUNT_ADDR as
 *   bootcount@a1c20000; there is nothing to pass.
 */
static ulong fh_bootcount_addr(void)
{
	ulong top = FH_DDR_BASE + gd->ram_size;

	if (IS_ENABLED(CONFIG_FULLHAN_V200) || IS_ENABLED(CONFIG_FULLHAN_865X) ||
	    IS_ENABLED(CONFIG_FULLHAN_V201))
		return top - SZ_1M + SZ_256K;
	if (IS_ENABLED(CONFIG_FULLHAN_V100) || IS_ENABLED(CONFIG_FULLHAN_8632))
		return top - SZ_2M + SZ_512K;
	return 0;
}

static u32 *fh_bootcount_word(void)
{
	ulong a = fh_bootcount_addr();

	return (u32 *)(a ? a : CONFIG_SYS_BOOTCOUNT_ADDR);
}

void bootcount_store(ulong a)
{
	writel((CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000) | (a & 0xffff),
	       fh_bootcount_word());
}

ulong bootcount_load(void)
{
	u32 v = readl(fh_bootcount_word());

	if ((v & 0xffff0000) != (CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000))
		return 0;
	return v & 0xffff;
}

/* U-Boot, relocated with its heap and stack, stays out of the ARC's 2 MB
 * and the counter's word */
ulong board_get_usable_ram_top(ulong total_size)
{
	return gd->ram_top - SZ_2M;
}

/*
 * bcargs: bootcount=0x<addr>, which the bootargs end in. They get it at
 * every boot and it is not saved, so that an environment an earlier
 * U-Boot saved, or one a user wrote, gets it too.
 */
static void fh_set_bootcount_env(void)
{
	static const char *const vars[] = { "bootargs", "bootargsnfs" };
	static const char add[] = " ${bcargs}";
	ulong a = fh_bootcount_addr();
	char buf[CONFIG_SYS_CBSIZE];
	int i;

	if (!a)
		return;
	snprintf(buf, sizeof(buf), "bootcount=0x%lx", a);
	env_set("bcargs", buf);

	for (i = 0; i < ARRAY_SIZE(vars); i++) {
		const char *v = env_get(vars[i]);

		if (!v || strstr(v, "${bcargs}") ||
		    strlen(v) + sizeof(add) > sizeof(buf))
			continue;
		strcpy(buf, v);
		strcat(buf, add);
		env_set(vars[i], buf);
	}
}

int misc_init_r(void)
{
	int ret = openipc_helper();

	/* After the helper: its first save keeps the default bootargs */
	fh_set_bootcount_env();
	return ret;
}

#ifdef CONFIG_ETH_DESIGNWARE
#define GMAC_GMII_ADDR		(FH_GMAC_BASE + 0x10)
#define GMAC_GMII_DATA		(FH_GMAC_BASE + 0x14)
#define GMII_BUSY		BIT(0)
#define GMII_WRITE		BIT(1)
#define GMII_CSR_100_150M	(1 << 2)	/* the vendor drivers' range */

/*
 * MDIO before the network device exists: the PHY set-up the vendor drivers
 * do before their generic PHY code runs
 */
static int fh_mdio(int addr, int reg, int write, u16 val)
{
	int t;

	if (write)
		writel(val, GMAC_GMII_DATA);
	writel(addr << 11 | reg << 6 | GMII_CSR_100_150M |
	       (write ? GMII_WRITE : 0) | GMII_BUSY, GMAC_GMII_ADDR);
	for (t = 0; t < 10000; t++) {
		if (!(readl(GMAC_GMII_ADDR) & GMII_BUSY))
			return write ? 0 : readl(GMAC_GMII_DATA) & 0xffff;
		udelay(1);
	}
	return -ETIMEDOUT;
}

#define fh_mdio_read(a, r)	fh_mdio(a, r, 0, 0)
#define fh_mdio_write(a, r, v)	fh_mdio(a, r, 1, v)

/*
 * The first address answering with a PHY ID, or -1. An all-ones half is
 * the bus floating, not an ID: an FH8852V200 with no PHY on the pads reads
 * 0x0000/0xffff at address 0, and taking that kept the internal PHY off.
 */
static int fh_phy_find(u32 *id)
{
	int addr;

	for (addr = 0; addr < 32; addr++) {
		int hi = fh_mdio_read(addr, MII_PHYSID1);
		int lo = fh_mdio_read(addr, MII_PHYSID2);

		if (hi < 0 || lo < 0 || hi == 0xffff || lo == 0xffff ||
		    (!hi && !lo))
			continue;
		*id = hi << 16 | lo;
		return addr;
	}
	return -1;
}

/* SYS_CTRL bit 24 is the MAC's 10/100 clock, beside the MAC's own FES */
void designware_board_adjust_link(struct phy_device *phydev)
{
	if (phydev->speed == SPEED_100)
		setbits_le32(FH_PMU_SYS_CTRL, FH_SYS_CTRL_MAC_100M);
	else
		clrbits_le32(FH_PMU_SYS_CTRL, FH_SYS_CTRL_MAC_100M);
}

#define PHY_ID_IP101G		0x02430c54
#define PHY_ID_RTL8201		0x001cc816
#define FH_SYS_CTRL_RMII_CLK	BIT(28)
#define FH_SYS_CTRL_EXT_CLK	BIT(26)

#ifndef CONFIG_FULLHAN_V201
/* The external PHYs' own set-up, as the vendor GMAC_PhyInit() does it */
static void fh_ext_phy_init(int addr, u32 id)
{
	if ((id & 0xfffffff0) == (PHY_ID_IP101G & 0xfffffff0)) {
		fh_mdio_write(addr, 20, 16);
		fh_mdio_write(addr, 16, 0x1006);
#ifndef CONFIG_FULLHAN_8632
		fh_mdio_write(addr, 26, 0xc5ed);	/* RXD drive */
#endif
		fh_mdio_write(addr, 20, 16);
	} else if ((id & 0xfffffff0) == (PHY_ID_RTL8201 & 0xfffffff0)) {
		fh_mdio_write(addr, 31, 7);
		fh_mdio_write(addr, 16, 0x1ffa);	/* RMII, clock in */
		fh_mdio_write(addr, 31, 0);
	}
}
#endif

#if defined(CONFIG_FULLHAN_V200) || defined(CONFIG_FULLHAN_865X)
/*
 * V200 and FH865x boards have either an RMII PHY on the MAC pads (an
 * FH8852V200 camera with a JL1101 is one) or use the SoC's own 10/100 PHY
 * (ID 0x00441400). As the vendor's auto_find_phy() does, try the
 * external one first -- the pads in their RMII functions, the internal PHY
 * off, the PHY reset with RXDV strapped low -- and fall back to the
 * internal one when nothing answers on MDIO. Unlike the vendor U-Boots,
 * which take only the IDs on their list, any PHY that answers is taken.
 */
#define FH_EPHY_REG0		(FH_PMU_BASE + 0x2108)
#define FH_PMU_SWRSTN_NSR	(FH_PMU_BASE + 0x078)

#define FH_PHY_RESET_GPIO	29
#define FH_PHY_RESET_PAD	64
#define FH_RXDV_GPIO		54
#define FH_RXDV_PAD		27

/* RMII_CLK, REF_CLK (the 50 MHz out), TXD0/1, TXEN, RXD0/1, RXDV, MDC, MDIO */
#define FH_RMII_PAD0		20
#define FH_RMII_PADS		10

static const u32 fh_rmii_pad_val[FH_RMII_PADS] = {
	0x10001120, 0x10001120, 0x10001120, 0x10001120, 0x10001120,
	0x10001120, 0x10001120, 0x10001120, 0x10001100, 0x10001100,
};

static const u16 fh_ephy_regs[][2] = {
	{ 0x1f, 0x100 }, { 0x12, 0x4824 }, { 0x1f, 0x200 }, { 0x18, 0 },
	{ 0x1f, 0x600 }, { 0x10, 0x555b }, { 0x14, 0x708f }, { 0x17, 0x575 },
	{ 0x18, 0 }, { 0x19, 0x408 }, { 0x1c, 0x8880 }, { 0x1f, 0x800 },
	{ 0x1d, 0x844 }, { 0x1f, 0x600 }, { 0x15, 0x1320 },
};

/* The MAC out of reset, at 100M until the link says otherwise */
static void fh_gmac_reset(void)
{
	setbits_le32(FH_PMU_SYS_CTRL, FH_SYS_CTRL_MAC_100M | FH_SYS_CTRL_RMII_CLK);
	fh_pmu_reset(FH_PMU_SWRST_AHB, FH_SWRST_GMAC);
}

static int fh_ext_phy_setup(void)
{
	u32 saved[FH_RMII_PADS + 1], id;
	int i, addr;

	for (i = 0; i < FH_RMII_PADS; i++) {
		saved[i] = readl(FH_PMU_PAD(FH_RMII_PAD0 + i));
		writel(fh_rmii_pad_val[i], FH_PMU_PAD(FH_RMII_PAD0 + i));
	}
	saved[FH_RMII_PADS] = readl(FH_PMU_PAD(FH_PHY_RESET_PAD));
	writel(0x10001100, FH_PMU_PAD(FH_PHY_RESET_PAD));	/* GPIO29 */

	/* fh_in_out_phy_sel_init(EXTERNAL_PHY): the internal PHY off */
	clrbits_le32(FH_EPHY_REG0, BIT(24));
	setbits_le32(FH_PMU_CLK_GATE1, BIT(0));
	fh_pmu_update(FH_PMU_CLK_DIV6, 0xf000000, 1 << 24);	/* 50 MHz ref */
	clrbits_le32(FH_PMU_CLK_GATE, BIT(25) | BIT(28));
	setbits_le32(FH_PMU_SYS_CTRL, FH_SYS_CTRL_EXT_CLK);

	/* fh_gmac_phy_reset(): RXDV is a strap, low through the reset */
	writel(0x01001030, FH_PMU_PAD(FH_RXDV_PAD));
	fh_gpio_output(FH_RXDV_GPIO, 0);
	fh_gpio_output(FH_PHY_RESET_GPIO, 1);
	mdelay(150);
	fh_gpio_output(FH_PHY_RESET_GPIO, 0);
	mdelay(10);
	fh_gpio_output(FH_PHY_RESET_GPIO, 1);
	writel(fh_rmii_pad_val[FH_RXDV_PAD - FH_RMII_PAD0],
	       FH_PMU_PAD(FH_RXDV_PAD));
	mdelay(10);

	fh_gmac_reset();
	addr = fh_phy_find(&id);
	if (addr >= 0) {
		printf("external PHY %08x at %d, ", id, addr);
		fh_ext_phy_init(addr, id);
		return 0;
	}

	/* Nothing there: the pads back as the board had them */
	for (i = 0; i < FH_RMII_PADS; i++)
		writel(saved[i], FH_PMU_PAD(FH_RMII_PAD0 + i));
	writel(saved[FH_RMII_PADS], FH_PMU_PAD(FH_PHY_RESET_PAD));
	return -ENODEV;
}

/*
 * The internal PHY: fh_in_out_phy_sel_init(INTERNAL_PHY),
 * fh_inside_phy_reset() and the register writes of fh_gmac_phyt.c
 */
static void fh_int_phy_setup(void)
{
	u32 trim, id;
	int addr, i, r;

	/* The MAC on the internal PHY, clocked from it */
	setbits_le32(FH_EPHY_REG0, BIT(24));
	setbits_le32(FH_PMU_CLK_GATE, BIT(25) | BIT(28));
	clrbits_le32(FH_PMU_CLK_GATE1, BIT(0));
	clrbits_le32(FH_PMU_SYS_CTRL, FH_SYS_CTRL_EXT_CLK);

	/* Reset it, then load the eFuse trim */
	setbits_le32(FH_EPHY_REG0, BIT(31));
	udelay(5);
	clrbits_le32(FH_EPHY_REG0, BIT(31));
	clrbits_le32(FH_PMU_SWRSTN_NSR, BIT(30));
	mdelay(10);
	setbits_le32(FH_PMU_SWRSTN_NSR, BIT(30));
	udelay(12);
	trim = readl(FH_PMU_EPHY_PARAM);
	fh_pmu_update(FH_EPHY_REG0, 0xf << 27,
		      (trim & BIT(4) ? trim & 0xf : 0) << 27);

	fh_gmac_reset();
	addr = fh_phy_find(&id);
	if (addr < 0)
		return;
	printf("internal PHY %08x at %d, ", id, addr);
	for (i = 0; i < ARRAY_SIZE(fh_ephy_regs); i++)
		fh_mdio_write(addr, fh_ephy_regs[i][0], fh_ephy_regs[i][1]);
	r = fh_mdio_read(addr, 0x15);
	if (r >= 0)
		fh_mdio_write(addr, 0x15,
			      (r & ~0x1f1f) | 0x1000 | 0x1f | BIT(13));
	fh_mdio_write(addr, 0x1f, 0);
}

static void fh_phy_setup(void)
{
	if (fh_ext_phy_setup())
		fh_int_phy_setup();
}
#elif defined(CONFIG_FULLHAN_V201)
#define FH_EPHY_BASE		0xF1800000
#define FH_PMU_SWRSTN_NSR	(FH_PMU_BASE + 0x078)

struct fh_ephy_reg {
	u16 reg;
	u32 val;
};

static const struct fh_ephy_reg fh_ephy_init1[] = {
	{ 0x1274, 0x3c3 }, { 0xb6c, 0xf04 }, { 0x1340, 0 },
	{ 0xba8, 0x20 }, { 0x18, 0xc02800 }, { 0x1c, 0x810000 },
	{ 0x20, 0x340c }, { 0x24, 0x10131500 }, { 0x28, 0x1402800 },
	{ 0x1c, 0xa1800000 }, { 0x28, 0x402800 }, { 0x14, 0x6000000 },
	{ 0x20, 0x2340c }, { 0xc, 0xba0edfff }, { 0x10, 0x7fcbf9de },
	{ 0xb98, 0xd150 }, { 0x1224, 0 }, { 0x12f0, 0 },
	{ 0xbc0, 0x7de }, { 0xbc8, 0x9de }, { 0x70c, 0x401 },
	{ 0xa84, 0x1d20 }, { 0x6d4, 0x3130 }, { 0xa6c, 0x818 },
	{ 0xaec, 0x1000 }, { 0x658, 0x1c00 }, { 0x7d4, 0x6900 },
	{ 0x6b8, 4 }, { 0x6e4, 0x4a0 }, { 0xbbc, 0x1759 },
	{ 0xbf8, 0x100 }, { 0x794, 0x9000 }, { 0x788, 0xb },
	{ 0x1378, 0x1823 },
};

static const struct fh_ephy_reg fh_ephy_init2[] = {
	{ 0x680, 0x552 }, { 0x1274, 0 }, { 0xb6c, 0x704 },
	{ 0x1340, 0 }, { 0xba8, 0 }, { 0x6c8, 0xc000 },
	{ 0x6e0, 0x8508 }, { 0x1360, 0x137 }, { 0x76c, 0x430 },
	{ 0x6b4, 0xfd00 },
};

static void fh_ephy_write(const struct fh_ephy_reg *r, int n)
{
	for (; n--; r++)
		writel(r->val, FH_EPHY_BASE + r->reg);
}

static void fh_ephy_trim(void)
{
	u32 trim = readl(FH_PMU_EPHY_PARAM);
	u32 cp = trim & BIT(15) ? trim >> 6 & 3 : 0;
	u32 tx100 = trim & BIT(5) ? trim & 0x1f : 0;
	u32 tx10 = trim & BIT(13) ? trim >> 8 & 0x1f : 0;

	if (trim & BIT(5))
		tx100 = tx100 < 16 ? 31 - tx100 : tx100 - 16;
	if (trim & BIT(13))
		tx10 = tx10 < 16 ? 31 - tx10 : tx10 - 16;

	fh_pmu_update(FH_EPHY_BASE + 0x18, 3 << 22, cp << 22);
	fh_pmu_update(FH_EPHY_BASE + 0xb7c, 3 << 6, cp << 6);
	fh_pmu_update(FH_EPHY_BASE + 0x24, 0x1f << 8, tx100 << 8);
	fh_pmu_update(FH_EPHY_BASE + 0x1308, 0x1f << 8, tx100 << 8);
	fh_pmu_update(FH_EPHY_BASE + 0x24, 0x1f << 16, tx10 << 16);
	fh_pmu_update(FH_EPHY_BASE + 0x1308, 0x1f, tx10);
}

static void fh_ephy_reset(void)
{
	clrbits_le32(FH_PMU_CLK_DIV7, BIT(7));
	clrbits_le32(FH_EPHY_BASE, 0x180);
	writel(0x247875, FH_EPHY_BASE + 0x28);
	writel(0x3c3, FH_EPHY_BASE + 0x1274);
	clrbits_le32(FH_PMU_CLK_GATE1, BIT(0));

	writel(~BIT(30), FH_PMU_SWRSTN_NSR);
	udelay(200);
	writel(0xffffffff, FH_PMU_SWRSTN_NSR);

	clrbits_le32(FH_EPHY_BASE + 0x1370, BIT(3));
	fh_ephy_write(fh_ephy_init1, ARRAY_SIZE(fh_ephy_init1));
	fh_pmu_update(FH_EPHY_BASE, 0xff000000, 0x23000000);
	fh_pmu_update(FH_EPHY_BASE + 0x4, 0xff, 0x18);
	fh_ephy_write(fh_ephy_init2, ARRAY_SIZE(fh_ephy_init2));
	fh_pmu_update(FH_EPHY_BASE + 0x778, 0xff00, 0x2400);
	fh_pmu_update(FH_EPHY_BASE + 0x77c, 0xff, 0x24);
	fh_ephy_trim();
	writel(3, FH_EPHY_BASE + 0x2c);
	setbits_le32(FH_EPHY_BASE + 0x7f8, BIT(8));
}

static bool fh_ephy_stuck(void)
{
	return (readl(FH_EPHY_BASE + 0x38) & 0x7f) == 0x20;
}

static int (*fh_mac_init)(struct eth_device *dev, struct bd_info *bis);

static int fh_eth_init(struct eth_device *dev, struct bd_info *bis)
{
	if (fh_ephy_stuck()) {
		puts("internal PHY stuck, setting it up again\n");
		fh_ephy_reset();
	}
	setbits_le32(FH_PMU_SYS_CTRL, FH_SYS_CTRL_MAC_100M | FH_SYS_CTRL_RMII_CLK);
	fh_pmu_reset(FH_PMU_SWRST_AHB, FH_SWRST_GMAC);
	return fh_mac_init(dev, bis);
}

/* A soft reset is not part of the vendor's sequence */
static int fh_ephy_probe(struct phy_device *phydev)
{
	phydev->flags |= PHY_FLAG_BROKEN_RESET;
	return 0;
}

static int fh_ephy_startup(struct phy_device *phydev)
{
	int i, bmsr;

	for (i = 0; ; i++) {
		bmsr = phy_read(phydev, MDIO_DEVAD_NONE, MII_BMSR);
		if (bmsr >= 0 && bmsr & BMSR_LSTATUS)
			break;
		if (!i)
			printf("%s Waiting for link", phydev->dev->name);
		if (i > PHY_ANEG_TIMEOUT / 50 || ctrlc()) {
			puts(" no link\n");
			phydev->link = 0;
			return -ETIMEDOUT;
		}
		if (!(i % 10))
			putc('.');
		mdelay(50);
	}
	if (i)
		puts(" done\n");
	phydev->link = 1;
	return genphy_parse_link(phydev);
}

/* The only PHY on this MAC, whatever revision its ID gives */
static struct phy_driver fh_ephy_driver = {
	.name		= "Fullhan internal PHY",
	.uid		= 0,
	.mask		= 0,
	.features	= PHY_BASIC_FEATURES,
	.probe		= fh_ephy_probe,
	.config		= genphy_config,
	.startup	= fh_ephy_startup,
	.shutdown	= genphy_shutdown,
};

static void fh_phy_setup(void)
{
	u32 id;
	int addr;

	fh_pmu_update(FH_PMU_CLK_DIV6, 0xf000000, 1 << 24);
	clrbits_le32(FH_PMU_CLK_GATE, BIT(25) | BIT(28));
	fh_ephy_reset();
	setbits_le32(FH_PMU_SYS_CTRL, FH_SYS_CTRL_MAC_100M | FH_SYS_CTRL_RMII_CLK);
	fh_pmu_reset(FH_PMU_SWRST_AHB, FH_SWRST_GMAC);

	addr = fh_phy_find(&id);
	if (addr >= 0)
		printf("internal PHY %08x at %d, ", id, addr);
	phy_register(&fh_ephy_driver);
}
#else
/*
 * An RMII PHY on the pads: IP101G, or RTL8201. RXDV is a strap, held low
 * through its GPIO while the PHY comes out of reset (fh_gmac_phy_reset()).
 */
#if defined(CONFIG_FULLHAN_8632)
#define FH_PHY_RESET_GPIO	2
#define FH_PAD_RXDV_GPIO	0x01101000
#define FH_PAD_RXDV		0x00101000
#else
#define FH_PHY_RESET_GPIO	11
#define FH_PAD_RXDV_GPIO	0x01101030
#define FH_PAD_RXDV		0x00101030
#endif
#define FH_RXDV_GPIO		41
#define FH_PAD_RXDV_NUM		26
#define FH_SYS_CTRL_RMII	(BIT(24) | BIT(25) | BIT(26))

static void fh_phy_setup(void)
{
	u32 id;
	int addr;

#ifdef CONFIG_FULLHAN_8632
	/* The PHY's 50 MHz reference from AC_MCLK: PLL1 / 12 */
	writel(0x0b77030b, FH_PMU_CLK_DIV6);
#endif
	writel(FH_PAD_RXDV_GPIO, FH_PMU_PAD(FH_PAD_RXDV_NUM));
	fh_gpio_output(FH_RXDV_GPIO, 0);
	fh_gpio_output(FH_PHY_RESET_GPIO, 1);
	mdelay(150);
	fh_gpio_output(FH_PHY_RESET_GPIO, 0);
	mdelay(10);
	fh_gpio_output(FH_PHY_RESET_GPIO, 1);
	writel(FH_PAD_RXDV, FH_PMU_PAD(FH_PAD_RXDV_NUM));
	mdelay(10);

	setbits_le32(FH_PMU_SYS_CTRL, FH_SYS_CTRL_RMII);
	fh_pmu_reset(FH_PMU_SWRST_AHB, FH_SWRST_GMAC);

	addr = fh_phy_find(&id);
	if (addr >= 0)
		fh_ext_phy_init(addr, id);
}
#endif

int board_eth_init(struct bd_info *bis)
{
	fh_phy_setup();
#ifdef CONFIG_FULLHAN_V201
	struct eth_device *dev;
	int ret = designware_initialize(FH_GMAC_BASE, PHY_INTERFACE_MODE_MII);

	dev = eth_get_dev_by_index(0);
	if (dev && dev->init != fh_eth_init) {
		fh_mac_init = dev->init;
		dev->init = fh_eth_init;
	}
	return ret;
#else
	return designware_initialize(FH_GMAC_BASE, PHY_INTERFACE_MODE_RMII);
#endif
}
#endif

#ifdef CONFIG_MMC_DW
/*
 * SD0: a DesignWare MMC with its internal DMA, at a 50 MHz card clock
 * source. Power is GPIO 5, low on, before V200.
 */
static struct dwmci_host fh_sdc0;

static void fh_sdc0_setup(void)
{
#if defined(CONFIG_FULLHAN_V200) || defined(CONFIG_FULLHAN_865X)
	clrbits_le32(FH_PMU_CLK_GATE, FH_GATE_SDC0);
	clrbits_le32(FH_PMU_CLK_GATE1, BIT(2));
	fh_pmu_update(FH_PMU_CLK_DIV3, 0xf00, 2 << 8);	/* 1200 / 8 / 3 */
	/* Drive at 180 degrees, sample at 0 */
	fh_pmu_update(FH_PMU_CLK_GATE1, 0xff << 16, 8 << 20);
#elif defined(CONFIG_FULLHAN_V201)
	clrbits_le32(FH_PMU_CLK_GATE, FH_GATE_SDC0);
	clrbits_le32(FH_PMU_CLK_GATE1, BIT(2));
	fh_pmu_update(FH_PMU_CLK_DIV3, 0xf00, 4 << 8);	/* 1000 / 4 / 5 */
	/* Drive at 180 degrees, sample at 0 */
	fh_pmu_update(FH_PMU_CLK_GATE1, 0x77 << 16, 4 << 20);
#elif defined(CONFIG_FULLHAN_V100)
	clrbits_le32(FH_PMU_CLK_GATE, FH_GATE_SDC0);
	fh_pmu_update(FH_PMU_CLK_DIV3, 0xf00, 0);		/* 100 / 2 */
	fh_pmu_update(FH_PMU_CLK_GATE1, 0x33 << 16, 2 << 20);
	fh_gpio_output(5, 0);
#elif defined(CONFIG_FULLHAN_8626)
	clrbits_le32(FH_PMU_CLK_GATE, FH_GATE_SDC0);
	fh_pmu_update(FH_PMU_CLK_DIV2, 0xf0000, 0);		/* 100 / 2 */
	fh_pmu_update(FH_PMU_BASE + 0x28, 0x780, 0x100);
	fh_gpio_output(5, 0);
#elif defined(CONFIG_FULLHAN_8632)
	fh_pmu_update(FH_PMU_CLK_DIV3, 0xf00, 5 << 8);		/* 600 / 2 / 6 */
	fh_pmu_update(FH_PMU_CLK_GATE1, 0x33 << 16, 2 << 20);
	fh_gpio_output(5, 0);
#endif
	fh_pmu_reset(FH_PMU_SWRST_AHB, FH_SWRST_SDC0);
}

int board_mmc_init(struct bd_info *bis)
{
	struct dwmci_host *host = &fh_sdc0;
	int ret;

	fh_sdc0_setup();
	host->name = "fh_sdc0";
	host->ioaddr = (void *)FH_SDC0_BASE;
	host->bus_hz = 50000000;
	host->dev_index = 0;
	host->buswidth = 4;
	ret = add_dwmci(host, 25000000, 400000);
#if defined(CONFIG_FULLHAN_8632) || defined(CONFIG_FULLHAN_8626)
	/*
	 * D2 and D3 are not bonded out on the FH8632's package; FH8626V100
	 * cameras wire SD0 1-bit and use the D1 pad as a GPIO
	 */
	if (!ret)
		host->cfg.host_caps &= ~MMC_MODE_4BIT;
#endif
	return ret;
}
#endif

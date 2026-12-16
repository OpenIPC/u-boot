// SPDX-License-Identifier: GPL-2.0+
/*
 * Novatek NA51089, NA51055, NA51084 and NS02501 camera boards: the device
 * tree the loader hands over, and the memory split the vendor kernels
 * expect in it.
 */

#include <common.h>
#include <env.h>
#include <env_flags.h>
#include <fdt_support.h>
#include <init.h>
#include <lmb.h>
#include <malloc.h>
#include <memalign.h>
#include <nand.h>
#include <net.h>
#include <netdev.h>
#include <openipc.h>
#include <phy_interface.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <asm/arch/na51089.h>
#include <linux/delay.h>
#include <linux/libfdt.h>
#include <linux/sizes.h>

DECLARE_GLOBAL_DATA_PTR;

/*
 * The rest of the vendor U-Boot's board set-up (nvt-na51089/
 * na51089_hw_init.c: nvt_ivot_hw_init_early(), nvt_ivot_hw_init()), in
 * its order. Its PHY reset on D_GPIO(1) is left out: that pin is its
 * EVB's (nvt-na51089-evb.h), not every board's.
 */
#define CG_SYSCLK		(NVT_CG_BASE + 0x10)
#define SYSCLK_CPU		(3 << 0)	/* 80 MHz, PLL8, 480 MHz */
#define SYSCLK_CPU_80		0
#define SYSCLK_CPU_PLL8		1
#define SYSCLK_CPU_480		2
#define SYSCLK_APB		(3 << 8)	/* 48, 60, 80, 120 MHz */
#define CG_PLL_EN		(NVT_CG_BASE + 0x00)
#define CG_PLL_STAT		(NVT_CG_BASE + 0x04)
#define CG_PLL8			BIT(8)		/* the CPU's PLL */
#define CG_CLK_SWITCH		(NVT_CG_BASE + 0xA0)
#define CG_CLKEN_70		(NVT_CG_BASE + 0x70)
#define OTP_TIMING		0xF0660010
#define OTP_TIMING_120		0xFF6050	/* at a 120 MHz APB */
#define CG_OTP_RSTN		BIT(28)		/* NS02501, in RSTN0 */

/*
 * PLL8's ratio, three bytes in three words: only where they are differs
 * between the dies (NT9852x SDK: arch/arm/mach-novatek/nvt_na51055_a32/
 * clock.c, CPU_CLOCK_RATE_RATIO*_OFS and *_528_OFS).
 */
static ulong nvt_pll8_ratio(void)
{
	switch (nvt_chip_id()) {
	case NVT_CHIP_NA51055:
		return NVT_CG_BASE + 0x1188;
	case NVT_CHIP_NA51084:
		return NVT_CG_BASE + 0x47E0;
	default:
		return NVT_CG_BASE + 0x4420;
	}
}

/* Wait 100 ms for (reg & mask) != 0; the vendor waits for ever */
static int nvt_wait_set(ulong reg, u32 mask)
{
	int i;

	for (i = 0; i < 100000; i++) {
		if (readl(reg) & mask)
			return 0;
		udelay(1);
	}
	return -ETIMEDOUT;
}

/* A new CPU clock source takes effect through this handshake */
static void nvt_cpu_clk_sel(u32 sel)
{
	clrsetbits_le32(CG_SYSCLK, SYSCLK_CPU, sel);
	writel(0x34, CG_CLK_SWITCH);
	if (nvt_wait_set(CG_CLK_SWITCH, BIT(3)))
		printf("CPU clock switch not acknowledged\n");
	writel(0x28, CG_CLK_SWITCH);
}

/*
 * PLL8's ratio for a CPU clock, 12 MHz * ratio / 2^17: NA51084's own
 * rates (1000 MHz unless the tree asks for 1200 or 1350, which only the
 * NT98529 is cleared for; the vendor checks that in the eFuse, here the
 * target does), else 960 MHz.
 */
static u32 nvt_pll8_for(u32 mhz)
{
	if (nvt_chip_id() != NVT_CHIP_NA51084)
		return 0xA00000;
	if (!IS_ENABLED(CONFIG_TARGET_NT98529) && mhz > 1000)
		mhz = 1000;
	switch (mhz) {
	case 1200:
		return 0x190000;
	case 1350:
		return 0x1C2000;
	default:
		return 0x14D555;
	}
}

/*
 * The vendor's nvt_cpu_freq: 480 MHz (and 80 on NA51089) from fixed
 * sources, anything else from PLL8 (nvt_pll8_for())
 */
static void nvt_set_cpu_mhz(u32 mhz)
{
	u32 sel = readl(CG_SYSCLK) & SYSCLK_CPU;
	ulong ratio = nvt_pll8_ratio();
	u32 pll8;

	if (mhz == 480 ||
	    (mhz == 80 && nvt_chip_id() == NVT_CHIP_NA51089)) {
		u32 want = mhz == 80 ? SYSCLK_CPU_80 : SYSCLK_CPU_480;

		if (sel == want)
			return;
		nvt_cpu_clk_sel(want);
		clrbits_le32(CG_PLL_EN, CG_PLL8);
		return;
	}
	if (sel != SYSCLK_CPU_PLL8) {
		setbits_le32(CG_PLL_EN, CG_PLL8);
		/* Not onto a PLL that has not locked: stay where it is */
		if (nvt_wait_set(CG_PLL_STAT, CG_PLL8)) {
			printf("CPU PLL8 not locked, clock left as is\n");
			return;
		}
		nvt_cpu_clk_sel(SYSCLK_CPU_PLL8);
	}
	pll8 = nvt_pll8_for(mhz);
	writel(pll8 & 0xff, ratio);
	writel((pll8 >> 8) & 0xff, ratio + 4);
	writel(pll8 >> 16, ratio + 8);
}

/* The eFuse controller's timing for the APB clock it runs at */
static void nvt_otp_timing(void)
{
	static const u32 timing[4] = {		/* 48, 60, 80, 120 MHz */
		0x692618, 0x8B3026, 0xAF4032, 0xFF6050,
	};

	writel(timing[(readl(CG_SYSCLK) & SYSCLK_APB) >> 8], OTP_TIMING);
}

/*
 * The vendor's nvt_apb_freq: 48, 60, 120, or anything else as 80 MHz.
 * The eFuse timing follows, which the vendor leaves at the old clock's.
 */
static void nvt_set_apb_mhz(u32 mhz)
{
	u32 sel = mhz == 48 ? 0 : mhz == 60 ? 1 : mhz == 120 ? 3 : 2;

	clrsetbits_le32(CG_SYSCLK, SYSCLK_APB, sel << 8);
	nvt_otp_timing();
}

/* The clocks the loader's device tree asks for: /cpus/cpu@0 */
static void nvt_set_clocks(void)
{
	const void *shm = (const void *)NVT_SHMINFO;
	const void *fdt;
	const fdt32_t *val;
	int node;

	if (memcmp(shm + NVT_SHM_LD_NVT, "LD_NVT", 6))
		return;
	fdt = (const void *)readl(shm + NVT_SHM_FDT_ADDR);
	if (fdt_check_header(fdt))
		return;
	node = fdt_first_subnode(fdt, fdt_path_offset(fdt, "/cpus"));
	if (node < 0)
		return;
	val = fdt_getprop(fdt, node, "clock-frequency", NULL);
	if (val)
		nvt_set_cpu_mhz(fdt32_to_cpu(*val) / 1000000);
	/* The NT9852x SDK's spelling, or NA51089's vendor U-Boot's */
	val = fdt_getprop(fdt, node, "apb-frequency", NULL);
	if (!val)
		val = fdt_getprop(fdt, node, "apb-frequenccy", NULL);
	if (val)
		nvt_set_apb_mhz(fdt32_to_cpu(*val) / 1000000);
}

/*
 * NS02501 (the NT98532/533 SDK's ns02501_hw_init.c, nvt-otp.c): the eFuse
 * controller's 120 MHz timing and its reset held, the AXI bridge
 * timeouts. Its otp_init() then waits 800 ms for a customer's eFuse
 * power-down, not done; its USB PHY set-up is compiled out, and its pad
 * power set-up reads /top nodes these trees do not have. The CPU clock
 * stays as the loader set it: the vendor's nvt_cpu_freq caps it at
 * 800 MHz unless an eFuse code allows more, and the trees ask for 800
 * (and for no APB clock).
 */
static void nvt_ns02501_init(void)
{
	writel(OTP_TIMING_120, OTP_TIMING);
	clrbits_le32(NVT_CG_RSTN0, CG_OTP_RSTN);
	writel(0x7c, 0xF0012018);
	writel(0x7c, 0xF0013018);
}

int board_init(void)
{
	if (IS_ENABLED(CONFIG_NVT_NS02501)) {
		nvt_ns02501_init();
		return 0;
	}

	/* nvt_ivot_hw_init_early() */
	nvt_otp_timing();
	clrbits_le32(CG_CLKEN_70, BIT(16));

	/* nvt_ivot_hw_init() */
	nvt_set_clocks();
	/* AXI bridge timeouts */
	writel(0x7c, 0xF0012018);
	writel(0x7c, 0xF0013018);
	/* The USB PHY, by the chip's revision, then powered down */
	if (readl(NVT_TOP_CHIP_ID) == 0x50210000) {
		setbits_le32(0xFF600400, BIT(21));
		setbits_le32(0xFF6001C8, BIT(31));
	} else {
		setbits_le32(0xF0600310, BIT(1));
		setbits_le32(0xF06001C8, BIT(5));
	}
	writel(0xFF, 0xF06010D0);
	writel(0x34, 0xF06010D4);
	writel(0x14, 0xF0601008);
	writel(0x88, 0xF0601000);
	writel(0x35, 0xF0601030);
	writel(0xFF, 0xF060102C);
	writel(0x20, 0xF0601028);
	writel(0x93, 0xF0601024);
	return 0;
}

/*
 * The loader leaves its device tree, which describes the board for the
 * vendor kernels, in DDR and its address in SHMINFO. OpenIPC uImages carry
 * no device tree, so bootm passes this one (${fdtaddr}). It lies where the
 * kernel is unpacked, so it is copied away first.
 */
static void nvt_fdt_init(void)
{
	const void *shm = (const void *)NVT_SHMINFO;
	const void *fdt;
	void *copy;

	if (memcmp(shm + NVT_SHM_LD_NVT, "LD_NVT", 6)) {
		printf("FDT:   no device tree from the loader\n");
		return;
	}
	fdt = (const void *)readl(shm + NVT_SHM_FDT_ADDR);
	if (fdt_check_header(fdt)) {
		printf("FDT:   bad device tree from the loader at %p\n", fdt);
		return;
	}
	copy = malloc(fdt_totalsize(fdt));
	if (!copy)
		return;
	memcpy(copy, fdt, fdt_totalsize(fdt));
	env_set_hex("fdtaddr", (ulong)copy);
}

#if CONFIG_NVT_REOLINK_SP_OFFSET
/* The records read so far are 6 KiB, in a partition of 512 KiB */
#define REOLINK_SP_LEN		SZ_16K
#define REOLINK_SP_SIZE		SZ_512K
#define REOLINK_SP_MAC_TAG	"<TmpMacAddr>"

/*
 * The factory MAC, from the stock firmware's static parameters
 * (NVT_REOLINK_SP_OFFSET). The element's place in the document
 * differs between boards, so it is looked up by name. The environment
 * is saved here because the first UBI attach takes these blocks, and
 * from then on it holds the only copy.
 */
static void nvt_reolink_mac(void)
{
	struct mtd_info *mtd = get_nand_dev_by_index(0);
	size_t len = REOLINK_SP_LEN;
	u8 mac[ARP_HLEN];
	char *buf, *s, *end;

	if (env_get("ethaddr") || !mtd)
		return;
	buf = malloc_cache_aligned(len + 1);
	if (!buf)
		return;
	if (nand_read_skip_bad(mtd, CONFIG_NVT_REOLINK_SP_OFFSET, &len,
			       NULL, REOLINK_SP_SIZE, (u_char *)buf))
		goto none;
	buf[len] = '\0';
	if (memcmp(buf, "CSPS", 4))
		goto none;
	s = strstr(buf + 4, REOLINK_SP_MAC_TAG);
	if (!s)
		goto none;
	s += strlen(REOLINK_SP_MAC_TAG);
	end = strchr(s, '<');
	if (!end)
		goto none;
	*end = '\0';
	if (eth_validate_ethaddr_str(s))
		goto none;
	string_to_enetaddr(s, mac);
	if (!is_valid_ethaddr(mac))
		goto none;
	printf("MAC:   %pM, from the factory record\n", mac);
	/* As openipc_helper() does, keep other data where the environment goes */
	if (env_set("ethaddr", s) ||
	    ((gd->flags & GD_FLG_ENV_DEFAULT) && !openipc_env_is_blank()) ||
	    env_save())
		printf("MAC:   not saved, the next start will not find it\n");
	free(buf);
	return;
none:
	printf("MAC:   no factory record at 0x%x\n",
	       CONFIG_NVT_REOLINK_SP_OFFSET);
	free(buf);
}
#else
static void nvt_reolink_mac(void)
{
}
#endif

int misc_init_r(void)
{
	int ret;

	nvt_reolink_mac();
	ret = openipc_helper();

	/* After the helper's first saveenv: the address is this boot's */
	nvt_fdt_init();
	return ret;
}

/*
 * U-Boot relocates to the top of the loader's region for it, not of the
 * DDR, as the vendor U-Boot does (its ram_size is that region). On the
 * NT98566 the top of the DDR is past 64 MiB, and there the MAC's DMA
 * never took a Tx descriptor (OpenIPC/u-boot#95). On the NT98562 it
 * also keeps clear of /nvt_memory_cfg/core2entry2, just above.
 */
ulong board_get_usable_ram_top(ulong total_size)
{
	return min_t(ulong, NVT_UBOOT_BASE + NVT_UBOOT_SIZE, nvt_keep_base());
}

/* What Linux gets of the DDR (mem=); the vendor media modules get the rest */
ulong nvt_osmem(void)
{
	char *end;
	ulong osmem = ustrtoul(env_get("osmem") ?: "", &end, 0);

	if (!osmem || osmem > gd->ram_size)
		osmem = gd->ram_size;
	return osmem;
}

/*
 * The device tree and initrd go where Linux can reach them: everything
 * past ${osmem} is reserved. lmb refuses a reservation that overlaps one
 * it has (U-Boot's own, up to the end of DDR), so only the gaps are.
 */
void board_lmb_reserve(struct lmb *lmb)
{
	struct lmb_property rsv[8];
	phys_addr_t lo = NVT_DDR_BASE + nvt_osmem();
	phys_addr_t hi = NVT_DDR_BASE + gd->ram_size;
	unsigned long i, n = min_t(unsigned long, lmb->reserved.cnt,
				   ARRAY_SIZE(rsv));

	/* A copy: the reservations below insert into the sorted list */
	memcpy(rsv, &lmb->reserved.region[0], n * sizeof(rsv[0]));
	for (i = 0; i < n && lo < hi; i++) {
		phys_addr_t base = rsv[i].base;
		phys_addr_t end = base + rsv[i].size;

		if (end <= lo || base >= hi)
			continue;
		if (base > lo)
			lmb_reserve(lmb, lo, base - lo);
		lo = max(lo, end);
	}
	if (lo < hi)
		lmb_reserve(lmb, lo, hi - lo);
}

/*
 * As the vendor U-Boot's nvt_boot: Linux gets the first ${osmem} of the
 * DDR, and the media pool of the vendor modules (/hdal-memory/media) the
 * rest. A second DDR die the tree gives the pool (NA51055 / NA51084:
 * <0x40000000 ...> after the first range) stays the pool's. The ranges
 * are in /hdal-memory's cells: one each on NA51089 and NA51055; on
 * NS02501 two address cells, [DDR id][address], so <0 address size>.
 */
int ft_board_setup(void *blob, struct bd_info *bd)
{
	ulong osmem = nvt_osmem();
	const fdt32_t *old;
	fdt32_t media[16] = { 0 };
	int node, len, i, j, ac, sc, w, n, ret;

	ret = fdt_fixup_memory(blob, NVT_DDR_BASE, osmem);
	if (ret)
		return ret;

	node = fdt_path_offset(blob, "/hdal-memory/media");
	if (node < 0)
		return nvt_keep_fdt(blob);
	ac = fdt_address_cells(blob, fdt_parent_offset(blob, node));
	sc = fdt_size_cells(blob, fdt_parent_offset(blob, node));
	w = ac + sc;
	if (ac < 1 || sc < 1 || w > 4)
		return -FDT_ERR_BADNCELLS;
	media[ac - 1] = cpu_to_fdt32(NVT_DDR_BASE + osmem);
	media[w - 1] = cpu_to_fdt32(nvt_media_end(osmem) - osmem);
	n = w;
	old = fdt_getprop(blob, node, "reg", &len);
	for (i = 0; old && i + w <= len / 4 && n + w <= ARRAY_SIZE(media);
	     i += w) {
		/* The first die's range: replaced by the one above */
		for (j = 0; j < ac - 1 && !old[i + j]; j++)
			;
		if (j == ac - 1 &&
		    fdt32_to_cpu(old[i + ac - 1]) < NVT_DDR_BASE + gd->ram_size)
			continue;
		memcpy(&media[n], &old[i], w * sizeof(media[0]));
		n += w;
	}
	ret = fdt_setprop(blob, node, "reg", media, n * sizeof(media[0]));
	return ret ?: nvt_keep_fdt(blob);
}

#ifdef CONFIG_NVT_EQOS
/*
 * Ethernet: the pins, clocks and embedded PHY around the MAC
 * (drivers/net/nvt_eqos.c), set up as by the vendor U-Boots'
 * eth_na51089.c and, on the NT9852x dies, eth_na51055.c, on NS02501
 * eth_ns02501.c. How the board is wired comes from the loader's device
 * tree, which the vendor kernels read too: /top@f0010000/eth pinmux.
 * Xiongmai NT98562 boards say 0x22, the embedded PHY with its LEDs on the
 * second pads; the NT9852x SDK's boards 0x12, on the first; the NS02501
 * SDK's boards 0, the embedded PHY.
 */
#define ETH_PIN_RMII		BIT(0)	/* an external PHY on the LCD pads */
#define ETH_PIN_INTERNAL	BIT(1)	/* the embedded PHY */
#define ETH_PIN_LED1		BIT(4)	/* its LEDs on the first pad pair */
#define ETH_PIN_LED2		BIT(5)	/* or the second */
#define ETH_PIN_RMII_2		BIT(6)	/* an external PHY on the P pads */
#define ETH_PIN_LED_ONLY	(3 << 10) /* one LED: the pair's 1st, 2nd */
/* The NT9852x dies' bits where they differ (eth_na51055.c PIN_ETH_CFG_*) */
#define ETH52X_RGMII		BIT(7)	/* NA51084 */
#define ETH52X_LED_ONLY		(3 << 8)

#define TOP_PINMUX_ETH84	(NVT_TOP_BASE + 0x10)	/* NA51084 [9:8] */
#define TOP_PINMUX_ETH		(NVT_TOP_BASE + 0x14)	/* RMII [3:2] [31:30] */
#define TOP_PINMUX_MISC		(NVT_TOP_BASE + 0x18)
#define MISC_PHY_LED(n)		((n) << 13)	/* LED pair 1, 2 */
#define MISC_PHY_CLK		BIT(28)		/* 25 MHz out to a PHY */
#define TOP_GPIO_P		(NVT_TOP_BASE + 0xA8)	/* pads as GPIO */
#define TOP_GPIO_L		(NVT_TOP_BASE + 0xB8)	/* NT9852x: the MAC's */
#define TOP_GPIO_DSI		(NVT_TOP_BASE + 0xD0)
#define TOP_GPIO_LCD		(NVT_TOP_BASE + 0xE8)
#define TOP_SRAM_SD		(NVT_TOP_BASE + 0x1000)
#define SRAM_SD_ETH		BIT(18)
#define PAD_DRV_P		(NVT_PAD_BASE + 0x50)
#define PAD_DRV_DSI		(NVT_PAD_BASE + 0x98)
#define CG_PLL6			BIT(6)
#define CG_CLKEN2		(NVT_CG_BASE + 0x78)
#define CG_ETH_PHY_CLK		BIT(24)
#define CG_ETH			BIT(29)		/* in CLKEN0, RSTN0 */

#define ETH_PLL_RSTN		(NVT_ETH_BASE + 0x84)	/* [31:30] */
#define ETH_PHY_SEL		(NVT_ETH_BASE + 0x3004)
#define PHY_SEL_EXT		BIT(4)
#define PHY_SEL_EXT_MASK	(3 << 4)	/* NA51089, NS02501 */
#define PHY_SEL_EXT_52X		BIT(8)
#define CG_PLL16		BIT(16)
#define ETH_LED_CTRL		(NVT_ETH_BASE + 0x300C)
#define LED_INV			(3 << 8)
#define ETH_RMII_CLK		(NVT_ETH_BASE + 0x3014)
#define RMII_REF_IN		BIT(0)
#define RMII_REF_OUT		BIT(4)
#define RMII_REF_CLK_I		BIT(5)
#define RMII_TXD_SRC		(3 << 30)
#define TXD_SRC_RGMII		(1 << 30)
#define PHY(off)		(NVT_ETH_PHY_BASE + (off))
#define PHY_CTRL		PHY(0x000)
#define PHY_SW_RESET		BIT(1)
#define PHY_PLLREGWR		BIT(3)
#define PHY_MDIO_ADDR		PHY(0x01C)
#define PHY_TRIM_SEL		PHY(0x368)	/* [7:5] RX, [4:2] TX */
#define PHY_TRIM_ROUT		PHY(0x374)	/* [5:3]; [2:0] T22 */
#define PHY_TRIM_DAC		PHY(0x378)	/* [4:0] */

int nvt_eqos_initialize(phy_interface_t intf);

static u32 nvt_fdt_u32(const void *fdt, const char *path, const char *prop,
		       u32 def)
{
	const fdt32_t *val = NULL;
	int node;

	if (fdt) {
		node = fdt_path_offset(fdt, path);
		if (node >= 0)
			val = fdt_getprop(fdt, node, prop, NULL);
	}
	return val ? fdt32_to_cpu(*val) : def;
}

/* RMII: pins, and which way the 50 MHz reference clock goes */
static void nvt_eth_rmii(const void *fdt, u32 pins)
{
	bool rmii2 = !(pins & ETH_PIN_RMII);

	if (rmii2) {
		setbits_le32(TOP_PINMUX_ETH, BIT(31) | BIT(3));
		clrsetbits_le32(TOP_GPIO_P, 0x73f, 0x800);
		setbits_le32(PAD_DRV_P, BIT(16));	/* REF_CLK, 8 mA */
	} else {
		setbits_le32(TOP_PINMUX_ETH, BIT(30) | BIT(2));
		clrsetbits_le32(TOP_GPIO_LCD, 0x3bf, 0x40);
		setbits_le32(PAD_DRV_DSI, BIT(10));	/* REF_CLK, 8 mA */
	}
	clrsetbits_le32(ETH_RMII_CLK, RMII_REF_IN | RMII_REF_OUT | RMII_TXD_SRC,
			RMII_REF_CLK_I |
			(nvt_fdt_u32(fdt, "/eth@f02b0000", "ref-clk-out", 0) ?
			 RMII_REF_OUT : RMII_REF_IN));
	setbits_le32(ETH_PHY_SEL, PHY_SEL_EXT);

	/* The PHY's 25 MHz crystal clock from the SoC */
	if (nvt_fdt_u32(fdt, "/eth@f02b0000", "sp-clk", 0)) {
		setbits_le32(CG_CLKEN2, CG_ETH_PHY_CLK);
		setbits_le32(TOP_PINMUX_MISC, MISC_PHY_CLK);
		if (rmii2) {
			clrbits_le32(TOP_GPIO_P, BIT(7));
			setbits_le32(PAD_DRV_P, BIT(14));
		} else {
			clrbits_le32(TOP_GPIO_LCD, BIT(10));
		}
	}
	/* The vendor resets the PHY on an EVB GPIO here, not done */
}

/*
 * The embedded PHY: on NA51089 its PLL out of reset first; power on, then
 * its own reset
 */
static void nvt_eth_phy_on(u32 led)
{
	if (nvt_chip_id() == NVT_CHIP_NA51089) {
		mdelay(20);
		clrbits_le32(ETH_PLL_RSTN, 3 << 30);
		mdelay(20);
		setbits_le32(ETH_PLL_RSTN, 3 << 30);
		mdelay(20);
	}

	setbits_le32(PHY(0xF8), BIT(7));
	udelay(20);
	clrbits_le32(PHY(0xC8), BIT(0));
	udelay(200);
	clrbits_le32(PHY(0xC8), BIT(1));
	udelay(250);
	clrbits_le32(PHY(0x2E8), BIT(0));
	clrbits_le32(PHY(0xCC), BIT(0));
	setbits_le32(PHY(0xDC), BIT(0));
	clrbits_le32(PHY(0x9C), BIT(0));

	/*
	 * NS02501 (eth_ns02501.c extphy0_clk_en()): the PHY's MDIO
	 * address, 1, and its analog trims. The vendor takes the trims
	 * from the eFuse through its closed reader; these are its
	 * defaults for a part without them (TX ROUT 0, DAC 0, SEL RX and
	 * TX 3), and its "best setting" T22 of 5. Linux's driver keeps
	 * what it finds there.
	 */
	if (IS_ENABLED(CONFIG_NVT_NS02501)) {
		setbits_le32(PHY_CTRL, PHY_SW_RESET);
		setbits_le32(PHY_MDIO_ADDR, 1);
		clrbits_le32(PHY_CTRL, PHY_SW_RESET);
		clrbits_le32(PHY_TRIM_ROUT, 7 << 3);
		clrbits_le32(PHY_TRIM_DAC, 0x1f);
		clrsetbits_le32(PHY_TRIM_SEL, 0xfc, 3 << 5 | 3 << 2);
		clrsetbits_le32(PHY_TRIM_ROUT, 7, 5);
	}

	setbits_le32(PHY_CTRL, PHY_SW_RESET);
	/* The break-link timer, and the LED mode, as the vendor */
	writel(0x53, PHY(0x288));
	writel(0x07, PHY(0x28C));
	writel(0xC9, PHY(0x284));
	writel(0x40, PHY(0x100));
	writel(led, ETH_LED_CTRL);
	mdelay(10);
	clrsetbits_le32(PHY_CTRL, PHY_SW_RESET, PHY_PLLREGWR);
}

/* The NT9852x dies' (eth_na51055.c: its pin, clock and PHY set-up) */
static int nvt_eth_init_52x(const void *fdt, u32 pins)
{
	bool na51084 = nvt_chip_id() == NVT_CHIP_NA51084;
	u32 ext = ETH_PIN_RMII |
		  (na51084 ? ETH_PIN_RMII_2 | ETH52X_RGMII : 0);
	bool phy_clk = nvt_fdt_u32(fdt, "/eth@f02b0000", "sp-clk", 0);
	u32 led = 0x312, pads = 3;	/* both LEDs, blinking */
	int n = pins & ETH_PIN_LED1 ? 1 : pins & ETH_PIN_LED2 ? 2 : 0;
	phy_interface_t intf = PHY_INTERFACE_MODE_MII;

	if (!(pins & (ext | ETH_PIN_INTERNAL)))
		return 0;

	if (n) {
		if (pins & ETH52X_LED_ONLY) {
			pads = pins & BIT(8) ? 1 : 2;
			led = 0x300;
		}
		clrbits_le32(TOP_GPIO_DSI, n == 1 ? pads : pads << 5);
		clrsetbits_le32(TOP_PINMUX_MISC, MISC_PHY_LED(3),
				MISC_PHY_LED(n));
	}
	if (nvt_fdt_u32(fdt, "/phy@f02b3800", "led-inv", 0))
		led &= ~LED_INV;

	/* mac_pinmux_en() */
	if (!na51084) {
		if (pins & ETH_PIN_RMII) {
			setbits_le32(TOP_PINMUX_MISC, 0x3000);
			clrbits_le32(TOP_GPIO_L, 0x40077f);
		}
	} else if (pins & ETH_PIN_RMII) {
		setbits_le32(TOP_PINMUX_ETH84, 0x100);
		clrbits_le32(TOP_GPIO_L, 0x40077f);
	} else if (pins & ETH_PIN_RMII_2) {
		setbits_le32(TOP_PINMUX_ETH84, 0x200);
		clrbits_le32(TOP_GPIO_L, 0x18f3800);
	} else if (pins & ETH52X_RGMII) {
		setbits_le32(TOP_PINMUX_ETH84, 0x300);
		clrbits_le32(TOP_GPIO_L, 0x1fff800);
	}
	if (pins & ETH_PIN_INTERNAL) {
		clrbits_le32(TOP_PINMUX_MISC, MISC_PHY_CLK);
	} else if (phy_clk) {
		setbits_le32(TOP_PINMUX_MISC, MISC_PHY_CLK);
		if (na51084 && !(pins & ETH_PIN_RMII))
			clrbits_le32(TOP_GPIO_DSI, BIT(0));
		else
			clrbits_le32(TOP_GPIO_L, BIT(7));
	}

	/* mac_clk_en(): NA51084's embedded PHY runs from 480 MHz */
	if (!na51084)
		setbits_le32(CG_PLL_EN, CG_PLL6);
	else if (!(pins & ETH_PIN_INTERNAL))
		setbits_le32(CG_PLL_EN, CG_PLL16);
	udelay(10);
	setbits_le32(NVT_CG_CLKEN0, CG_ETH);
	udelay(10);
	setbits_le32(NVT_CG_RSTN0, CG_ETH);
	udelay(10);
	clrbits_le32(TOP_SRAM_SD, SRAM_SD_ETH);

	/* extphy_clk_en() */
	if (pins & ETH52X_RGMII & ext) {
		clrsetbits_le32(ETH_RMII_CLK, RMII_TXD_SRC,
				RMII_REF_OUT | TXD_SRC_RGMII);
		intf = PHY_INTERFACE_MODE_RGMII;
	} else if (pins & ext) {
		clrsetbits_le32(ETH_RMII_CLK,
				RMII_REF_IN | RMII_REF_OUT |
				(na51084 ? RMII_TXD_SRC : 0),
				RMII_REF_CLK_I |
				(nvt_fdt_u32(fdt, "/eth@f02b0000", "ref-clk-out",
					     0) ? RMII_REF_OUT : RMII_REF_IN));
		intf = PHY_INTERFACE_MODE_RMII;
	}
	if (pins & ext) {
		setbits_le32(ETH_PHY_SEL, PHY_SEL_EXT_52X);
		if (phy_clk) {
			setbits_le32(CG_CLKEN2, CG_ETH_PHY_CLK);
			setbits_le32(TOP_PINMUX_MISC, MISC_PHY_CLK);
			clrbits_le32(TOP_GPIO_L, BIT(7));
		}
		/* The vendor resets the PHY on an EVB GPIO here, not done */
	} else {
		clrbits_le32(ETH_PHY_SEL, PHY_SEL_EXT_52X);
	}
	/* Powered either way, as by eqos_probe_hwinit() */
	nvt_eth_phy_on(led);

	return nvt_eqos_initialize(intf);
}

/*
 * NS02501 (eth_ns02501.c: mac0_pinmux_en(), mac0_clk_en(),
 * extphy0_clk_en()). Its pinmux bits are its own: RMII on the DSI pads
 * (0x1) or the P pads (0x2), the PHY's 25 MHz from the SoC (0x100);
 * anything else is the embedded PHY. The vendor muxes no LED pins and
 * has no RGMII on this die.
 */
#define ETH02501_RMII_1		BIT(0)
#define ETH02501_RMII_2		BIT(1)
#define ETH02501_EXTPHYCLK	BIT(8)
#define TOP_GPIO_DSI_02501	(NVT_TOP_BASE + 0xC8)
#define PAD_DRV_DSI_02501	(NVT_PAD_BASE + 0x44)
#define PAD_DRV_P_02501		(NVT_PAD_BASE + 0x30)
#define RMII_REF_PAD		BIT(2)

static int nvt_eth_init_ns02501(const void *fdt, u32 pins)
{
	int rmii = pins & ETH02501_RMII_1 ? 1 : pins & ETH02501_RMII_2 ? 2 : 0;
	bool phy_clk = nvt_fdt_u32(fdt, "/eth0@f02b0000", "sp-clk", 0) ||
		       (pins & ETH02501_EXTPHYCLK);
	bool ref_out = nvt_fdt_u32(fdt, "/eth0@f02b0000", "ref-clk-out", 0);

	/* The RMII pins, their drive at level 1 */
	if (rmii == 1) {
		/* PHYCLK, TXCTL, TXD0, TXD1, RXCLK */
		clrsetbits_le32(PAD_DRV_DSI_02501, 0x3fcc00, 0x154400);
		clrsetbits_le32(TOP_PINMUX_ETH, 3 << 30, 1 << 30);
		clrbits_le32(TOP_GPIO_DSI_02501, 0x3bf);
	} else if (rmii == 2) {
		clrsetbits_le32(PAD_DRV_P_02501, 0xc3003f, 0x410015);
		clrsetbits_le32(TOP_PINMUX_ETH, 3 << 30, 2 << 30);
		clrbits_le32(TOP_GPIO_P, 0x73f);
	}

	setbits_le32(CG_PLL_EN, CG_PLL6);
	udelay(10);
	setbits_le32(NVT_CG_CLKEN0, CG_ETH);
	udelay(10);
	setbits_le32(NVT_CG_RSTN0, CG_ETH);
	udelay(10);

	if (rmii) {
		/* The reference clock from the pad, or out to the PHY */
		clrsetbits_le32(ETH_RMII_CLK,
				RMII_REF_IN | RMII_REF_OUT | RMII_REF_PAD |
				RMII_TXD_SRC,
				RMII_REF_CLK_I |
				(ref_out ? RMII_REF_OUT : RMII_REF_IN));
		setbits_le32(ETH_PHY_SEL, PHY_SEL_EXT);
	} else {
		/*
		 * The vendor sets bit 4 for the external PHY (as on NA51089)
		 * but clears bit 8 (as on NT9852x) for the embedded one:
		 * clear both
		 */
		clrbits_le32(ETH_PHY_SEL, PHY_SEL_EXT_MASK | PHY_SEL_EXT_52X);
		nvt_eth_phy_on(0x312);
	}
	if (phy_clk) {
		setbits_le32(CG_CLKEN2, CG_ETH_PHY_CLK);
		if (rmii) {
			setbits_le32(TOP_PINMUX_MISC, MISC_PHY_CLK);
			setbits_le32(TOP_PINMUX_ETH, rmii << 2);
			if (rmii == 1)
				clrbits_le32(TOP_GPIO_DSI_02501, BIT(10));
			else
				clrbits_le32(TOP_GPIO_P, BIT(11));
		}
	}
	/*
	 * The vendor resets an external PHY on DSI_GPIO 6 (RMII_1) or
	 * P_GPIO 7 (RMII_2) here, its EVB's wiring: not done
	 */

	return nvt_eqos_initialize(rmii ? PHY_INTERFACE_MODE_RMII :
				   PHY_INTERFACE_MODE_MII);
}

int board_eth_init(struct bd_info *bis)
{
	const void *fdt = (const void *)env_get_hex("fdtaddr", 0);
	u32 pins = nvt_fdt_u32(fdt, "/top@f0010000/eth", "pinmux",
			       ETH_PIN_INTERNAL);
	bool rmii = pins & (ETH_PIN_RMII | ETH_PIN_RMII_2);

	if (IS_ENABLED(CONFIG_NVT_NS02501))
		return nvt_eth_init_ns02501(fdt, pins);
	if (nvt_chip_id() != NVT_CHIP_NA51089)
		return nvt_eth_init_52x(fdt, pins);
	u32 led = 0x312, pads = 3;	/* both LEDs, blinking */
	int n = pins & ETH_PIN_LED1 ? 1 : pins & ETH_PIN_LED2 ? 2 : 0;

	if (!rmii && !(pins & ETH_PIN_INTERNAL))
		return 0;

	/* The PHY's LEDs, on either of two pad pairs */
	if (n) {
		if (pins & ETH_PIN_LED_ONLY) {
			pads = pins & BIT(10) ? 1 : 2;
			led = 0x300;
		}
		clrbits_le32(TOP_GPIO_DSI, n == 1 ? pads : pads << 5);
		clrsetbits_le32(TOP_PINMUX_MISC, MISC_PHY_LED(3),
				MISC_PHY_LED(n));
	}
	if (nvt_fdt_u32(fdt, "/phy@f02b3800", "led-inv", 0))
		led &= ~LED_INV;

	clrbits_le32(TOP_PINMUX_ETH, 0xc000000c);
	if (!rmii)
		clrbits_le32(TOP_PINMUX_MISC, MISC_PHY_CLK);

	setbits_le32(CG_PLL_EN, CG_PLL6);
	udelay(10);
	setbits_le32(NVT_CG_CLKEN0, CG_ETH);
	udelay(10);
	setbits_le32(NVT_CG_RSTN0, CG_ETH);
	udelay(10);
	clrbits_le32(TOP_SRAM_SD, SRAM_SD_ETH);

	if (rmii)
		nvt_eth_rmii(fdt, pins);
	else
		clrbits_le32(ETH_PHY_SEL, 3 << 4);
	/* Powered either way, as by the vendor */
	nvt_eth_phy_on(led);

	return nvt_eqos_initialize(rmii ? PHY_INTERFACE_MODE_RMII :
				   PHY_INTERFACE_MODE_MII);
}
#endif

// SPDX-License-Identifier: GPL-2.0+
/*
 * Novatek NA51103 (NT98332) / NA51090 (NT98633) NVR boards: the device
 * tree the loader hands over, the memory split the vendor kernels expect
 * in it, and the Ethernet set-up.
 *
 * The boot chain is the board's own up to here: the mask ROM, the board's
 * loader (DDR training), its BL31 (TF-A v2.2), which enters U-Boot in
 * AArch64 at EL2 and stays resident at 0x1F00000 for PSCI. Or, with
 * NVT_NA511XX_A32, the loader (OpenIPC's image carries the board's)
 * starts U-Boot in AArch32, in the secure SVC mode, with no BL31.
 */

#include <common.h>
#include <env.h>
#include <fdt_support.h>
#include <init.h>
#include <lmb.h>
#include <malloc.h>
#include <netdev.h>
#include <openipc.h>
#include <phy_interface.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <asm/arch/hardware.h>
#include <linux/delay.h>
#include <linux/libfdt.h>

DECLARE_GLOBAL_DATA_PTR;

#ifdef CONFIG_NVT_NA511XX_A32
/*
 * In AArch32 there is no BL31 to set the cores up for Linux. As the SDK's
 * nvt-na51103_a32 U-Boot: lowlevel_init's CNTVOFF = 0 (from Monitor
 * mode, with SCR.NS set for the write), board_init()'s CPUECTLR.SMPEN,
 * and nvt_ivot_hw_init()'s AXI bridge timeouts; and the system counter
 * on, as its board_early_init_f() makes sure.
 */
static void nvt_a32_cpu_init(void)
{
	u32 lo, hi;

	asm volatile(
		"cps	#0x16\n"		/* Monitor */
		"mrc	p15, 0, r1, c1, c1, 0\n"	/* SCR */
		"isb\n"
		"orr	r0, r1, #1\n"
		"mcr	p15, 0, r0, c1, c1, 0\n"
		"isb\n"
		"mov	r0, #0\n"
		"mcrr	p15, 4, r0, r0, c14\n"	/* CNTVOFF */
		"isb\n"
		"mcr	p15, 0, r1, c1, c1, 0\n"
		"isb\n"
		"cps	#0x13\n"		/* back to SVC */
		: : : "r0", "r1", "memory");

	asm volatile("mrrc p15, 1, %0, %1, c15" : "=r" (lo), "=r" (hi));
	lo |= BIT(6);					/* SMPEN */
	asm volatile("mcrr p15, 1, %0, %1, c15" : : "r" (lo), "r" (hi));

	if (!(readl(NVT_SYSCNT_CTRL) & BIT(0)))
		writel(BIT(0), NVT_SYSCNT_CTRL);

	writel(0x7c, NVT_AXI_BRIDGE0_TMO);
	writel(0x7c, NVT_AXI_BRIDGE1_TMO);
}
#endif

int board_init(void)
{
#ifdef CONFIG_NVT_NA511XX_A32
	nvt_a32_cpu_init();
#endif
	return 0;
}

/*
 * The loader leaves its device tree, which describes the board for the
 * vendor kernels, in DDR and its address in SHMINFO. OpenIPC uImages carry
 * no device tree, so bootm passes this one (${fdtaddr}). It lies where the
 * kernel is put (0x80000 on), so it is copied away first.
 */
static void nvt_fdt_init(void)
{
	const void *fdt = nvt_loader_fdt();
	void *copy;

	if (!fdt) {
		printf("FDT:   no device tree from the loader\n");
		return;
	}
	copy = malloc(fdt_totalsize(fdt));
	if (!copy)
		return;
	memcpy(copy, fdt, fdt_totalsize(fdt));
	env_set_hex("fdtaddr", (ulong)copy);
}

int misc_init_r(void)
{
	int ret = openipc_helper();

	/* After the helper's first saveenv: the address is this boot's */
	nvt_fdt_init();
	return ret;
}

/*
 * U-Boot relocates to the top of the loader's region for it
 * (/nvt_memory_cfg/uboot), as the vendor U-Boot does, not to the top of
 * the DDR.
 */
ulong board_get_usable_ram_top(ulong total_size)
{
	return NVT_UBOOT_BASE + NVT_UBOOT_SIZE;
}

/* What Linux gets of the DDR (mem=); the vendor media modules get the rest */
static ulong nvt_osmem(void)
{
	char *end;
	ulong osmem = ustrtoul(env_get("osmem") ?: "", &end, 0);

	if (!osmem || osmem > gd->ram_size)
		osmem = gd->ram_size;
	return osmem;
}

/* Reserve [lo, hi) where lmb has nothing yet: it refuses overlaps */
static void nvt_lmb_reserve_gaps(struct lmb *lmb, phys_addr_t lo,
				 phys_addr_t hi)
{
	struct lmb_property rsv[8];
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
 * The device tree and initrd go where Linux can reach them: everything
 * past ${osmem} is reserved. BL31's secure megabyte is the tree's
 * /reserved-memory, which bootm reserves itself.
 */
void board_lmb_reserve(struct lmb *lmb)
{
	nvt_lmb_reserve_gaps(lmb, NVT_DDR_BASE + nvt_osmem(),
			     NVT_DDR_BASE + gd->ram_size);
}

/* Write a <base size> reg in the cells of the node's parent */
static int nvt_set_reg(void *blob, int node, u64 base, u64 size)
{
	int parent = fdt_parent_offset(blob, node);
	int ac = fdt_address_cells(blob, parent);
	int sc = fdt_size_cells(blob, parent);
	fdt32_t reg[8];
	int i;

	if (ac < 1 || sc < 1 || ac + sc > ARRAY_SIZE(reg))
		return -FDT_ERR_BADNCELLS;
	/* Values in the low cells; the vendor's 4-cell addresses lead with 0 */
	for (i = 0; i < ac; i++)
		reg[i] = cpu_to_fdt32(i == ac - 1 ? (u32)base :
				      i == ac - 2 ? (u32)(base >> 32) : 0);
	for (i = 0; i < sc; i++)
		reg[ac + i] = cpu_to_fdt32(i == sc - 1 ? (u32)size :
					   i == sc - 2 ? (u32)(size >> 32) : 0);
	return fdt_setprop(blob, node, "reg", reg, (ac + sc) * sizeof(reg[0]));
}

/*
 * As the vendor U-Boot's nvt_boot: Linux gets the first ${osmem} of the
 * DDR, and the media pool of the vendor modules (/hdal-memory/media) the
 * rest. The tree keeps BL31 out of Linux's reach itself
 * (/reserved-memory, no-map).
 */
int ft_board_setup(void *blob, struct bd_info *bd)
{
	ulong osmem = nvt_osmem();
	int node, ret;

	ret = fdt_fixup_memory(blob, NVT_DDR_BASE, osmem);
	if (ret)
		return ret;

	node = fdt_path_offset(blob, "/hdal-memory/media");
	if (node < 0)
		return 0;
	return nvt_set_reg(blob, node, NVT_DDR_BASE + osmem,
			   gd->ram_size - osmem);
}

#ifdef CONFIG_NVT_EQOS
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

int nvt_eqos_register(const char *name, ulong base, phy_interface_t intf,
		      u32 cr);

/*
 * /top/eth pinmux in the loader's tree (the vendor's PIN_ETH_CFG): how
 * the first MAC is wired
 */
#define ETH_PIN_RGMII		BIT(0)	/* an RGMII PHY on the first pads */
#define ETH_PIN_RMII		BIT(4)	/* an RMII PHY on the first pads */
#define ETH_PIN_REFCLK		BIT(8)	/* the PHY's 25 MHz from the SoC */
#define ETH_PIN_RST		BIT(9)	/* the PHY's reset on E_GPIO 1 */

#define TOP(off)		(NVT_TOP_BASE + (off))
#define CG(off)			(NVT_CG_BASE + (off))
#define PAD(off)		(NVT_PAD_BASE + (off))
#define GLUE(off)		(NVT_ETH_BASE + 0x3000 + (off))
#define EPHY(off)		(NVT_ETH_BASE + 0x3800 + (off))

#define GPIO_DIR(n)		(NVT_GPIO_BASE + 0x30 + ((n) >> 5) * 4)
#define GPIO_SET(n)		(NVT_GPIO_BASE + 0x60 + ((n) >> 5) * 4)
#define GPIO_CLR(n)		(NVT_GPIO_BASE + 0x90 + ((n) >> 5) * 4)
#ifdef CONFIG_NVT_NA51090
#define E_GPIO(n)		(0x80 + (n))
#define S_GPIO(n)		(0xC0 + (n))
#else
#define E_GPIO(n)		(0x60 + (n))
#endif

/* A GPIO as an output, at @val */
static void nvt_gpio_out(unsigned int n, int val)
{
	writel(BIT(n & 31), val ? GPIO_SET(n) : GPIO_CLR(n));
	setbits_le32(GPIO_DIR(n), BIT(n & 31));
}

/* The PHY's reset: low for 10 ms, then 50 ms before MDIO, as the vendor */
static void nvt_phy_reset(unsigned int gpio)
{
	nvt_gpio_out(gpio, 0);
	mdelay(10);
	nvt_gpio_out(gpio, 1);
	mdelay(50);
}

#ifdef CONFIG_NVT_NA51103
#define S_GPIO(n)		(0xA0 + (n))

/* The second MAC's bits in /top/eth pinmux (PIN_ETH2_CFG_*) */
#define ETH2_PIN_RGMII		BIT(12)
#define ETH2_PIN_RMII		BIT(16)
#define ETH2_PIN_REFCLK		BIT(20)
/* The PHY's LEDs (PIN_ETH_CFG_{ACT,LINK}_LED_*) */
#define ETH_PIN_ACT_LED		BIT(24)	/* J_GPIO 1 */
#define ETH_PIN_ACT_LED_2	BIT(25)	/* D_GPIO 8 */
#define ETH_PIN_LINK_LED	BIT(26)	/* J_GPIO 2 */
#define ETH_PIN_LINK_LED_2	BIT(27)	/* D_GPIO 9 */

/*
 * The two MACs as eth_na51103.c's v_nvt_plat_info[] has them. The boards'
 * trees name the one they use: Xiongmai's NBD80N3xRA eth0 (an RGMII PHY),
 * the AHB80N04R-MH-V3 eth1 (the embedded PHY).
 */
struct nvt_mac {
	ulong base;
	u32 rgmii, rmii, refclk;
	u32 clken, rstn, phyclk;	/* CG+0x70, CG+0x94, CG+0x74 bits */
	u32 top_phyclk;			/* TOP+0x0C: the PHY's clock out */
	u32 top_gpio;			/* TOP: the pads' GPIO select */
	unsigned int mode_shift, mdio_shift;	/* TOP+0x0C fields */
	unsigned int rst_gpio;
};

static const struct nvt_mac nvt_macs[] = {
	{
		NVT_ETH_BASE, ETH_PIN_RGMII, ETH_PIN_RMII,
		ETH_PIN_REFCLK, BIT(27), BIT(16), BIT(7), BIT(8),
		0xB0, 0, 12, E_GPIO(1),
	}, {
		NVT_ETH1_BASE, ETH2_PIN_RGMII, ETH2_PIN_RMII,
		ETH2_PIN_REFCLK, BIT(28), BIT(18), BIT(8), BIT(16),
		0xC0, 4, 20, S_GPIO(1),
	},
};

/*
 * The embedded PHY's power-on and set-up, as eth_na51103.c's
 * eth_phy_poweron(), phy_set_mdio_addr() (the first MAC's only),
 * phy_sw_reset_enable(), set_break_link_timer(), set_led_blinking() and
 * phy_sw_reset_disable(), at the MAC's own PHY window
 */
static void nvt_eth_phy_on(const struct nvt_mac *m)
{
	ulong ephy = m->base + 0x3800;

	setbits_le32(ephy + 0xF8, BIT(7));
	udelay(20);
	clrbits_le32(ephy + 0xC8, BIT(0));
	udelay(200);
	clrbits_le32(ephy + 0xC8, BIT(1));
	udelay(250);
	clrbits_le32(ephy + 0x2E8, BIT(0));
	clrbits_le32(ephy + 0xCC, BIT(0));
	setbits_le32(ephy + 0xDC, BIT(0));
	clrbits_le32(ephy + 0x9C, BIT(0));

	if (m == &nvt_macs[0]) {
		/* MDIO address 1 */
		setbits_le32(ephy, BIT(1));
		setbits_le32(ephy + 0x1C, 1);
		clrbits_le32(ephy, BIT(1));
	}
	setbits_le32(ephy, BIT(1));
	writel(0x53, ephy + 0x288);
	writel(0x07, ephy + 0x28C);
	writel(0xC9, ephy + 0x284);
	writel(0x40, ephy + 0x100);
	writel(0x312, m->base + 0x300C);
	mdelay(10);
	clrsetbits_le32(ephy, BIT(1), BIT(3));
}

/* The LED pins the tree asks for, as eth_parse_phy_intf() */
static void nvt_eth_leds(u32 pins)
{
	if (pins & ETH_PIN_ACT_LED) {
		clrsetbits_le32(TOP(0x14), 0x3, 0x1);
		clrbits_le32(TOP(0xA4), BIT(1));
	} else if (pins & ETH_PIN_ACT_LED_2) {
		clrsetbits_le32(TOP(0x14), 0x3, 0x2);
		clrbits_le32(TOP(0xB4), BIT(8));
	}
	if (pins & ETH_PIN_LINK_LED) {
		clrsetbits_le32(TOP(0x14), 0x30, 0x10);
		clrbits_le32(TOP(0xA4), BIT(2));
	} else if (pins & ETH_PIN_LINK_LED_2) {
		clrsetbits_le32(TOP(0x14), 0x30, 0x20);
		clrbits_le32(TOP(0xB4), BIT(9));
	}
}

/* A u32 property of a node, or @def */
static u32 nvt_node_u32(const void *fdt, int node, const char *prop, u32 def)
{
	const fdt32_t *val = node >= 0 ?
			     fdt_getprop(fdt, node, prop, NULL) : NULL;

	return val ? fdt32_to_cpu(*val) : def;
}

/*
 * The MAC the loader's tree describes, as eth_na51103.c finds it by its
 * node: the first enabled "nvt,synopsys_eth" node, by the low 32 bits of
 * its reg (a 2-cell AArch64 address leads with 0x2), whatever the node is
 * named (Xiongmai's eth0@f0440000 / eth1@f0450000, eth0@2,f0440000).
 * Without one, the first MAC. *node is the MAC's node or -1.
 */
static const struct nvt_mac *nvt_eth_mac(const void *fdt, int *node)
{
	int n, i, len;

	*node = -1;
	if (!fdt)
		return &nvt_macs[0];
	for (n = fdt_node_offset_by_compatible(fdt, -1, "nvt,synopsys_eth");
	     n >= 0;
	     n = fdt_node_offset_by_compatible(fdt, n, "nvt,synopsys_eth")) {
		const fdt32_t *reg = fdt_getprop(fdt, n, "reg", &len);
		int ac = fdt_address_cells(fdt, fdt_parent_offset(fdt, n));
		const char *st = fdt_getprop(fdt, n, "status", NULL);

		if ((st && strcmp(st, "okay") && strcmp(st, "ok")) ||
		    !reg || ac < 1 ||
		    len < ac * (int)sizeof(*reg))
			continue;
		for (i = 0; i < ARRAY_SIZE(nvt_macs); i++) {
			if (fdt32_to_cpu(reg[ac - 1]) == (u32)nvt_macs[i].base) {
				*node = n;
				return &nvt_macs[i];
			}
		}
	}
	return &nvt_macs[0];
}

/*
 * The MAC as the vendor U-Boot's eth_na51103.c sets it up:
 * mac{0,1}_pinmux_en(), mac{0,1}_clk_en(), extphy{0,1}_clk_en(), for the
 * first pad set (the vendor's second one is compiled out). Xiongmai's
 * NBD80N3xRA say 0x701 (an RGMII PHY on the first MAC, its clock and
 * reset from the SoC), the AHB80N04R-MH-V3 0xA000000 (no PHY pins: the
 * embedded PHY, on the second MAC, its LEDs on D_GPIO 8/9).
 */
static ulong nvt_eth_setup(const void *fdt)
{
	int node;
	const struct nvt_mac *m = nvt_eth_mac(fdt, &node);
	u32 pins = nvt_fdt_u32(fdt, "/top/eth", "pinmux", 0);
	bool ext_clk = pins & m->refclk ||
		       nvt_node_u32(fdt, node, "sp-clk", 0);
	phy_interface_t intf;
	ulong glue = m->base + 0x3000;

	nvt_eth_leds(pins);

	if (pins & m->rmii) {
		intf = PHY_INTERFACE_MODE_RMII;
		clrsetbits_le32(TOP(0x0C), 7 << m->mode_shift,
				2 << m->mode_shift);
		clrsetbits_le32(TOP(0x0C), 3 << m->mdio_shift,
				1 << m->mdio_shift);
		clrbits_le32(TOP(m->top_gpio), 0xCE3C);		/* not GPIO */
	} else if (pins & m->rgmii) {
		intf = PHY_INTERFACE_MODE_RGMII;
		/* PHY clock, Tx clock, control and data at 8 mA */
		if (m == &nvt_macs[0]) {
			clrsetbits_le32(PAD(0x90), 0xf, 0x1);
			clrsetbits_le32(PAD(0x94), 0xffffff, 0x111111);
		} else {
			clrsetbits_le32(PAD(0x98), 0xf, 0x1);
			clrsetbits_le32(PAD(0x9C), 0xffffff, 0x111111);
		}
		clrsetbits_le32(TOP(0x0C), 7 << m->mode_shift,
				1 << m->mode_shift);
		clrsetbits_le32(TOP(0x0C), 3 << m->mdio_shift,
				1 << m->mdio_shift);
		clrbits_le32(TOP(m->top_gpio), 0xFFFC);		/* not GPIO */
	} else {
		intf = PHY_INTERFACE_MODE_MII;
		/* The embedded PHY on this MAC: TOP+0x0C [31] */
		if (m == &nvt_macs[0])
			setbits_le32(TOP(0x0C), BIT(31));
		else
			clrbits_le32(TOP(0x0C), BIT(31));
	}

	/* PLL7, the MAC's clock, out of reset */
	setbits_le32(CG(0x00), BIT(7));
	udelay(10);
	setbits_le32(CG(0x70), m->clken);
	udelay(10);
	setbits_le32(CG(0x94), m->rstn);
	udelay(10);

	if (intf == PHY_INTERFACE_MODE_RMII) {
		u32 v = readl(glue + 0x14);

		/* The reference clock: from the PHY, or out to it */
		v &= ~(BIT(2) | BIT(4) | 3 << 30);
		v |= BIT(0) | BIT(5);
		if (nvt_node_u32(fdt, node, "ref-clk-out", 0))
			v = (v & ~BIT(0)) | BIT(4);
		writel(v, glue + 0x14);
	} else if (intf == PHY_INTERFACE_MODE_RGMII) {
		/* As the vendor: [31:30] kept, Tx data from RGMII */
		writel((readl(glue + 0x14) & (3 << 30)) | 1 << 30 | 3 << 4,
		       glue + 0x14);
	}
	if (intf == PHY_INTERFACE_MODE_MII) {
		clrbits_le32(glue + 0x04, 3 << 4);	/* the embedded PHY */
		nvt_eth_phy_on(m);
	} else {
		setbits_le32(glue + 0x04, BIT(4));	/* an external one */
		writel(0x1FF, glue + 0x0C);
	}

	/* The PHY's 25 MHz out of the SoC (whatever the PHY, as the vendor) */
	if (ext_clk) {
		setbits_le32(CG(0x74), m->phyclk);
		setbits_le32(TOP(0x0C), m->top_phyclk);
		if (intf != PHY_INTERFACE_MODE_MII)
			clrbits_le32(TOP(m->top_gpio), BIT(0));
	}
	/* An external PHY's reset */
	if (intf != PHY_INTERFACE_MODE_MII)
		nvt_phy_reset(m->rst_gpio);
	return m->base;
}
#endif /* CONFIG_NVT_NA51103 */

#ifdef CONFIG_NVT_NA51090
#define ETH2_PIN_RGMII		BIT(12)	/* an RGMII PHY on the first pads */
#define ETH2_PIN_RGMII_2	BIT(13)	/* or on the second */
#define ETH2_PIN_RMII		BIT(16)
#define ETH2_PIN_RMII_2		BIT(17)
#define ETH2_PIN_REFCLK		BIT(20)	/* the PHY's 25 MHz from the SoC */

/* The tree's eth0 node: Xiongmai-style "eth0@2,f0210000", or the SDK's */
static int nvt_eth_node(const void *fdt)
{
	int node = fdt_path_offset(fdt, "/eth0@2,f0210000");

	return node >= 0 ? node : fdt_path_offset(fdt, "/eth1@2,f0210000");
}

/*
 * The MAC at 0x2_F021_0000, which the boards' tree calls eth0 and Linux
 * uses as eth0, as the vendor U-Boot's eth_na51090.c sets up its MAC1:
 * mac1_pinmux_en(), mac1_clk_en(), extphy1_clk_en(). It has no embedded
 * PHY. The NT98633 NVR says 0x502501: RGMII on the second pads, the PHY's
 * clock from the SoC, its reset on S_GPIO 19.
 */
static ulong nvt_eth_setup(const void *fdt)
{
	u32 pins = nvt_fdt_u32(fdt, "/top/eth", "pinmux", ETH2_PIN_RGMII);
	int node = fdt ? nvt_eth_node(fdt) : -1;
	const fdt32_t *spclk = node >= 0 ?
			       fdt_getprop(fdt, node, "sp-clk", NULL) : NULL;
	const fdt32_t *refout = node >= 0 ?
				fdt_getprop(fdt, node, "ref-clk-out", NULL) : NULL;
	bool ext_clk = pins & ETH2_PIN_REFCLK ||
		       (spclk && fdt32_to_cpu(*spclk));
	int pad = pins & (ETH2_PIN_RGMII_2 | ETH2_PIN_RMII_2) ? 2 : 1;
	phy_interface_t intf = pins & (ETH2_PIN_RMII | ETH2_PIN_RMII_2) ?
			       PHY_INTERFACE_MODE_RMII :
			       PHY_INTERFACE_MODE_RGMII;

	if (intf == PHY_INTERFACE_MODE_RMII) {
		clrsetbits_le32(TOP(0x0C), 7 << 4, (pad == 1 ? 2 : 4) << 4);
	} else if (pad == 1) {
		clrsetbits_le32(PAD(0x98), 0xf, 0x1);
		clrsetbits_le32(PAD(0x9C), 0xffffff, 0x111111);
		clrsetbits_le32(TOP(0x0C), 7 << 4, 1 << 4);
	} else {
		clrsetbits_le32(PAD(0xA8), 0xf << 8, 0x1 << 8);
		clrsetbits_le32(PAD(0xAC), 0xffffff << 8, 0x111111 << 8);
		clrsetbits_le32(TOP(0x0C), 7 << 4, 3 << 4);
	}
	clrsetbits_le32(TOP(0x0C), 3 << 20, pad << 20);		/* MDIO */
	if (pad == 1) {
		clrbits_le32(TOP(0xB0), intf == PHY_INTERFACE_MODE_RMII ?
			     0xCE3C0000 : 0xFFFC0000);
	} else {
		clrbits_le32(TOP(0xC0), intf == PHY_INTERFACE_MODE_RMII ?
			     0x38F00000 : 0xFFF00000);
		clrbits_le32(TOP(0xC4), 0x3);
	}

	/* PLL7, the MAC's clock, out of reset */
	setbits_le32(CG(0x00), BIT(7));
	udelay(10);
	setbits_le32(CG(0x70), BIT(28));
	udelay(10);
	setbits_le32(CG(0x94), BIT(17));
	udelay(10);

	if (intf == PHY_INTERFACE_MODE_RMII) {
		u32 v = readl(GLUE(0x14));

		v &= ~(BIT(2) | BIT(4) | 3 << 30);
		v |= BIT(0) | BIT(5);
		if (refout && fdt32_to_cpu(*refout))
			v = (v & ~BIT(0)) | BIT(4);
		writel(v, GLUE(0x14));
	} else {
		writel((readl(GLUE(0x14)) & (3 << 30)) | 1 << 30 | 3 << 4,
		       GLUE(0x14));
	}
	setbits_le32(GLUE(0x04), BIT(4));	/* an external PHY */
	writel(0x1FF, GLUE(0x0C));

	if (ext_clk) {
		setbits_le32(CG(0x74), BIT(8));
		setbits_le32(TOP(0x0C), BIT(16));
		if (pad == 1)
			clrbits_le32(TOP(0xB0), BIT(16));
		else
			clrbits_le32(TOP(0xC0), BIT(18));
	}
	nvt_phy_reset(pad == 1 ? E_GPIO(17) : S_GPIO(19));
	return NVT_ETH_BASE;
}
#endif /* CONFIG_NVT_NA51090 */

int board_eth_init(struct bd_info *bis)
{
	const void *fdt = nvt_loader_fdt();

	/*
	 * phylib binds the PHY as the vendor does, as MII: the PHY keeps
	 * its strapped RGMII delays, and the MAC follows the speed it
	 * negotiates (1000, 100 or 10 Mb/s).
	 */
	ulong base = nvt_eth_setup(fdt);

	return nvt_eqos_register("eqos", base, PHY_INTERFACE_MODE_MII,
				 NVT_ETH_MDIO_CR);
}
#endif /* CONFIG_NVT_EQOS */

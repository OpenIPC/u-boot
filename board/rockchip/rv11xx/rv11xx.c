// SPDX-License-Identifier: GPL-2.0+
/*
 * OpenIPC on Rockchip RV11xx cameras: the DRAM size from the preloader
 * ATAGs the DDR-init blob leaves, the SPI NAND as nand0, and the OpenIPC
 * boot layer from misc_init_r().
 */
#include <common.h>
#include <dm.h>
#include <env.h>
#include <fdtdec.h>
#include <lmb.h>
#include <linux/ioport.h>
#include <init.h>
#include <nand.h>
#include <openipc.h>
#include <linux/mtd/mtd.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <linux/delay.h>
#include <linux/sizes.h>
#include "keep.h"

DECLARE_GLOBAL_DATA_PTR;

/*
 * The DDR blob's ATAGs, 8 KiB below 2 MiB (Rockchip's
 * arch-rockchip/rk_atags.h, which mainline does not carry): a list of
 * { size in words, tag, ... }, ended by ATAG_NONE. ATAG_DDR_MEM is
 * { count, flags?, data[2 * 10] }: bank i's base in data[i], its size in
 * data[count + i].
 */
#define ATAGS_PHYS_BASE		0x1fe000
#define ATAGS_SIZE		0x2000
#define ATAG_CORE		0x54410001
#define ATAG_NONE		0x00000000
#define ATAG_DDR_MEM		0x54410052

static u64 rv11xx_atag_dram_size(void)
{
	u32 *p = (u32 *)ATAGS_PHYS_BASE;
	u32 *end = (u32 *)(ATAGS_PHYS_BASE + ATAGS_SIZE);

	if (p[1] != ATAG_CORE)
		return 0;
	while (p < end && p[0] >= 2 && p[1] != ATAG_NONE) {
		if (p[1] == ATAG_DDR_MEM) {
			u32 count = p[2], i;
			u64 size = 0;

			/* bank[] (u64, two words each) after count, version */
			for (i = 0; i < count && i < 10; i++) {
				u32 *b = &p[4 + 2 * (count + i)];

				size += b[0] | (u64)b[1] << 32;
			}
			return size;
		}
		p += p[0];
	}
	return 0;
}

int dram_init(void)
{
	u64 size = rv11xx_atag_dram_size();

	/*
	 * Without ATAGs (a DDR blob that leaves none): the smallest RV1103's
	 * 64 MiB, safe on every part
	 */
	if (!size)
		size = SZ_64M;
	/*
	 * No more than fits below the registers (a 4 GiB RV1126 reports
	 * 4 GiB, which would wrap ram_top to 0 on this 32-bit CPU)
	 */
	gd->ram_size = min_t(u64, size, RV11XX_SDRAM_MAX);
	return 0;
}

/*
 * All of it but the boot counter's block (keep.h): U-Boot relocates to its
 * top (mainline's Rockchip SPL asks too)
 */
ulong board_get_usable_ram_top(ulong total_size)
{
	return gd->ram_base + gd->ram_size -
	       (IS_ENABLED(CONFIG_OPENIPC) ? RV11XX_KEEP_SIZE : 0);
}

#if defined(CONFIG_SYS_NAND_SELF_INIT) && !defined(CONFIG_SPL_BUILD)
/*
 * Mainline's spi-nand is a DM MTD device, registered by its probe as
 * spi-nand0. The environment and the nand command want it as nand0:
 * take it out of the MTD table and let nand_register() put it back
 * under that name (mtdids maps nand0 to the kernel's spi-nand0), as on
 * openipc-axera.
 */
void board_nand_init(void)
{
	struct udevice *dev;
	struct mtd_info *mtd;
	int ret;

	ret = uclass_get_device_by_driver(UCLASS_MTD,
					  DM_DRIVER_GET(spinand), &dev);
	if (ret) {
		printf("SPI NAND: not found (%d)\n", ret);
		return;
	}
	mtd = dev_get_uclass_priv(dev);
	del_mtd_device(mtd);
	ret = nand_register(0, mtd);
	if (ret)
		printf("SPI NAND: nand_register: %d\n", ret);
}
#endif

/*
 * The kernel's mem= when the environment has none: all of the DRAM. The
 * Rockchip kernel reserves the media buffers itself, as CMA from its
 * device tree, instead of an MMZ pool behind mem=.
 */
static void rv11xx_osmem(void)
{
	char buf[16];

	if (env_get("osmem"))
		return;
	snprintf(buf, sizeof(buf), "%luM", (ulong)(gd->ram_size / SZ_1M));
	env_set("osmem", buf);
}

#if defined(CONFIG_ROCKCHIP_RV1126) && defined(CONFIG_OF_BOARD_SETUP)
/*
 * OP-TEE's memory, when this U-Boot was started through it: the NAND
 * image's u-boot.dtsi names it (/reserved-memory/optee@8400000), beside the
 * FIT entry that loads OP-TEE. It is the range the vendor U-Boot keeps out
 * of the kernel's memory banks; a U-Boot with no such node (NOR) reserves
 * nothing.
 */
static bool rv1126_optee_region(struct resource *res)
{
	ofnode node;

	ofnode_for_each_subnode(node, ofnode_path("/reserved-memory")) {
		const char *name = ofnode_get_name(node);

		if (name && !strncmp(name, "optee", 5) &&
		    !ofnode_read_resource(node, 0, res))
			return true;
	}
	return false;
}

/*
 * Nothing bootm places (the kernel's devicetree, a ramdisk) goes there.
 * bootm starts lmb without this devicetree (boot_start_lmb()), so the node
 * alone does not keep it out. Where lmb is started with the devicetree
 * (TFTP), it reserves the node itself with LMB_NOMAP; the same range with
 * the same flag is then one reservation, not a conflict.
 */
void board_lmb_reserve(struct lmb *lmb)
{
	struct resource res;

	if (rv1126_optee_region(&res))
		lmb_reserve_flags(lmb, res.start, resource_size(&res),
				  LMB_NOMAP);
}


/*
 * And the kernel does not map it: a no-map reservation in its devicetree,
 * because OpenIPC's mem= replaces the memory banks, and a kernel that maps
 * secure memory takes an abort. A reservation the devicetree already has
 * for exactly this range is made no-map too (fdtdec_add_reserved_memory()
 * leaves an existing one as it is). Failing here stops the boot.
 */
static int rv1126_optee_fdt(void *blob)
{
	struct resource res;
	struct fdt_memory optee;
	int parent, node, ret;

	if (!rv1126_optee_region(&res))
		return 0;

	optee.start = res.start;
	optee.end = res.end;
	ret = fdtdec_add_reserved_memory(blob, "optee", &optee, NULL, 0, NULL,
					 FDTDEC_RESERVED_MEMORY_NO_MAP);
	if (ret) {
		printf("OP-TEE: cannot reserve its memory in the kernel's devicetree (%d)\n",
		       ret);
		return ret;
	}

	parent = fdt_path_offset(blob, "/reserved-memory");
	fdt_for_each_subnode(node, blob, parent) {
		struct fdt_resource r;

		if (fdt_get_resource(blob, node, "reg", 0, &r) ||
		    r.start != res.start || r.end != res.end)
			continue;
		ret = fdt_setprop_empty(blob, node, "no-map");
		if (ret) {
			printf("OP-TEE: cannot make its reservation no-map (%d)\n",
			       ret);
			return ret;
		}
	}
	return 0;
}
#endif

#if defined(CONFIG_OF_BOARD_SETUP) && !defined(CONFIG_SPL_BUILD)
int ft_board_setup(void *blob, struct bd_info *bd)
{
	if (IS_ENABLED(CONFIG_OPENIPC) && rv11xx_keep_fdt(blob)) {
		printf("bootcount: cannot reserve it in the kernel's devicetree\n");
		return -1;
	}
#ifdef CONFIG_ROCKCHIP_RV1126
	return rv1126_optee_fdt(blob);
#else
	return 0;
#endif
}
#endif

#ifdef CONFIG_ROCKCHIP_RV1126
/*
 * The memory bus priorities Rockchip's SPL sets (rockchip-linux/u-boot
 * next-dev, arch/arm/mach-rockchip/rv1126/rv1126.c, arch_cpu_init), which
 * the vendor kernel runs on. Reset leaves the CPU at priority 2 and the
 * video masters at 1, and a 4K sensor (IMX415 3864x2192@30, 892 Mb/s on
 * four lanes) then overflows the CIF's FIFO on the first frame: the
 * capture stops, the ISP gets no second frame. The table puts the CIF at 2,
 * the CPU and the rest of the video path at 1, and turns on the ISP's
 * dynamic priority.
 *
 * The QoS registers are in the power domains, so every domain is switched
 * on and its bus released first, as the vendor SPL does. The kernel's
 * power-domain driver turns the unused ones off again and saves and
 * restores these values across that (pm_domains.c). NPU and VEPU run from
 * vdd_logic, which board_init() has set by now (REGULATOR_PWM).
 */
#define RV1126_PMU_BASE			0xff3e0000
#define PMU_BUS_IDLE_SFTCON(n)		(0xc0 + (n) * 4)
#define PMU_BUS_IDLE_ACK		0xd0
#define PMU_BUS_IDLE_ST			0xd8
#define PMU_NOC_AUTO_CON0		0xe0
#define PMU_NOC_AUTO_CON1		0xe4
#define PMU_PWR_DWN_ST			0x108
#define PMU_PWR_GATE_SFTCON		0x110
#define RV1126_CRU_BASE			0xff490000
#define CRU_CLKSEL_CON65		0x204
#define CRU_CLKSEL_CON67		0x20c

static const struct {
	u32 reg;
	u32 val;
} rv1126_qos[] = {
	{ 0xfe810008, 0x303 },	/* USB host */
	{ 0xfe810088, 0x303 },	/* USB OTG */
	{ 0xfe820088, 0x101 },	/* decompressor */
	{ 0xfe820108, 0x303 },	/* DMA */
	{ 0xfe820188, 0x101 },	/* MCU data */
	{ 0xfe820208, 0x101 },	/* MCU instruction */
	{ 0xfe830008, 0x101 },	/* A7 */
	{ 0xfe840008, 0x303 },	/* GMAC */
	{ 0xfe850008, 0x101 },	/* NPU */
	{ 0xfe860008, 0x303 },	/* eMMC */
	{ 0xfe860088, 0x303 },	/* NANDC */
	{ 0xfe860208, 0x303 },	/* SFC */
	{ 0xfe868008, 0x303 },	/* SDMMC */
	{ 0xfe86c008, 0x303 },	/* SDIO */
	{ 0xfe870008, 0x101 },	/* VEPU read 0 */
	{ 0xfe870088, 0x101 },	/* VEPU read 1 */
	{ 0xfe870108, 0x101 },	/* VEPU write */
	{ 0xfe880008, 0x101 },	/* ISPP M0 */
	{ 0xfe880088, 0x101 },	/* ISPP M1 */
	{ 0xfe890008, 0x101 },	/* ISP */
	{ 0xfe890088, 0x202 },	/* CIF lite */
	{ 0xfe890108, 0x202 },	/* CIF */
	{ 0xfe8a0008, 0x101 },	/* IEP */
	{ 0xfe8a0088, 0x101 },	/* RGA read */
	{ 0xfe8a0108, 0x101 },	/* RGA write */
	{ 0xfe8a0188, 0x202 },	/* VOP */
	{ 0xfe8b0008, 0x101 },	/* VDPU */
	{ 0xfe8c0008, 0x101 },	/* JPEG */
	{ 0xfe8d0008, 0x101 },	/* crypto */
	{ 0xfe890018, 0x1 },	/* ISP: dynamic priority */
};

static void rv1126_bus_priorities(void)
{
	void __iomem *pmu = (void __iomem *)RV1126_PMU_BASE;
	u32 pd_st, idle_ack, idle_st;
	int i, delay;

	/* NPU clocks under 300 MHz before its domain comes up */
	writel(0x00ff0055, RV1126_CRU_BASE + CRU_CLKSEL_CON65);
	writel(0x00ff0055, RV1126_CRU_BASE + CRU_CLKSEL_CON67);
	/* an idle bus gates its clocks, and comes back with them */
	writel(0xffffffff, pmu + PMU_NOC_AUTO_CON0);
	writel(0xffffffff, pmu + PMU_NOC_AUTO_CON1);

	writel(0xffff0000, pmu + PMU_PWR_GATE_SFTCON);
	for (delay = 1000; delay && readl(pmu + PMU_PWR_DWN_ST); delay--)
		udelay(1);
	writel(0xffff0000, pmu + PMU_BUS_IDLE_SFTCON(0));
	writel(0xffff0000, pmu + PMU_BUS_IDLE_SFTCON(1));
	for (delay = 1000; delay && readl(pmu + PMU_BUS_IDLE_ACK); delay--)
		udelay(1);
	for (delay = 1000; delay && readl(pmu + PMU_BUS_IDLE_ST); delay--)
		udelay(1);

	/*
	 * A QoS register behind a domain that is down, or a bus still idle,
	 * aborts the access: every domain up and every release acknowledged,
	 * or nothing is written
	 */
	pd_st = readl(pmu + PMU_PWR_DWN_ST);
	idle_ack = readl(pmu + PMU_BUS_IDLE_ACK);
	idle_st = readl(pmu + PMU_BUS_IDLE_ST);
	if (pd_st || idle_ack || idle_st) {
		printf("Bus priorities not set: power down 0x%08x, idle ack 0x%08x, idle 0x%08x\n",
		       pd_st, idle_ack, idle_st);
		return;
	}

	for (i = 0; i < ARRAY_SIZE(rv1126_qos); i++)
		writel(rv1126_qos[i].val, rv1126_qos[i].reg);
}
#endif

#ifdef CONFIG_MISC_INIT_R
int misc_init_r(void)
{
#ifdef CONFIG_ROCKCHIP_RV1126
	rv1126_bus_priorities();
#endif
	rv11xx_osmem();
	return openipc_helper();
}
#endif

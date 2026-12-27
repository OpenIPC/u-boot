// SPDX-License-Identifier: GPL-2.0+
/*
 * Ingenic ISVP boards (the T-series camera reference design and the
 * cameras built on it): board/ingenic/isvp{,_t20,_t21,_t23,_t30,_t31}/board.c of
 * OpenIPC/u-boot-ingenic and board/ingenic/isvp_t40/board.c of
 * OpenIPC/u-boot-t40, one file for every SoC.
 *
 * The board-specific parts are what OpenIPC added there for cameras that
 * differ from the reference board: SD card power switches on GPIOs and,
 * when there is no Ethernet PHY, "nogmac" for the kernel.
 *
 * Copyright (c) 2013-2019 Ingenic Semiconductor Co.,Ltd
 */

#include <common.h>
#include <bootcount.h>
#include <bootm.h>
#include <env.h>
#include <init.h>
#include <net.h>
#include <netdev.h>
#include <openipc.h>
#include <vsprintf.h>
#include <linux/delay.h>
#include <linux/sizes.h>
#include <asm/addrspace.h>
#include <asm/io.h>
#include <asm/gpio.h>
#include <asm/arch/clk.h>
#include <mach/ingenic.h>
#ifdef CONFIG_A1
#include <a1_ddr.h>
#endif

/* The clock parents clk_init() sets in the SPL */
struct cgu_clk_src cgu_clk_src[] = {
#if defined(CONFIG_T10)
	{VPU, MPLL},
	{MACPHY, MPLL},
	{MSC, APLL},
	{SSI, MPLL},
	{CIM, MPLL},
	{ISP, MPLL},
	{I2S, APLL},
#elif defined(CONFIG_T20)
	{VPU, MPLL},
	{MACPHY, MPLL},
	{MSC, APLL},
	{SSI, MPLL},
	{CIM, VPLL},
	{ISP, MPLL},
	{I2S, APLL},
#elif defined(CONFIG_T21) || defined(CONFIG_T30)
	{HELIX, MPLL},
	{MACPHY, MPLL},
	{MSC, APLL},
	{SSI, MPLL},
	{CIM, VPLL},
	{ISP, MPLL},
	{I2S, VPLL},
#elif defined(CONFIG_T23)
	{AVPU, MPLL},
	{MACPHY, CONFIG_MACPHY_SEL_PLL},
	{MSC, APLL},
	{SSI, MPLL},
	{CIM, MPLL},
	{ISP, MPLL},
	{I2S_SPK, APLL},
	{I2S_MIC, APLL},
#elif defined(CONFIG_T31)
	{AVPU, MPLL},
	{MACPHY, MPLL},
	{MSC, APLL},
	{SSI, MPLL},
	{CIM, VPLL},
	{ISP, MPLL},
	{I2S_SPK, APLL},
	{I2S_MIC, APLL},
#elif defined(CONFIG_T40)
	{EL150, APLL},
	{MACPHY, MPLL},
	{MSC, MPLL},
	{SFC_CLK, MPLL},
	{CIM0, APLL},
	{CIM1, APLL},
	{CIM2, APLL},
	{ISP, MPLL},
	{I2S, APLL},
#elif defined(CONFIG_T41)
	{EL200, APLL},
	{MACPHY, MPLL},
	{MSC, APLL},
	{MSC1, MPLL},
	{SFC0, MPLL},
	{SFC1, MPLL},
	{CIM0, APLL},
	{ISPA, MPLL},
	{ISPS, MPLL},
	{ISPM, MPLL},
	{I2S, APLL},
#elif defined(CONFIG_A1)
	{MAC0PHY, EPLL},
	{MAC0TXCDR, EPLL},
	{MAC0PTPCDR, EPLL},
	{MAC1PHY, EPLL},
	{MAC1TXCDR, EPLL},
	{MSC, MPLL},
	{MSC1, MPLL},
	{SFC0, MPLL},
	{SFC1, MPLL},
	{I2S, APLL},
#endif
	{SRC_EOF, SRC_EOF}
};

#ifndef CONFIG_SPL_BUILD

int jz_net_initialize(struct bd_info *bis);
int a1_xgmac_initialize(struct bd_info *bis);
void jz_mmc_init(void);

int board_early_init_f(void)
{
#if defined(CONFIG_T23)
	/* UART1 PB23/PB24 pull-up, for boards without external pull-ups */
	writel(0x1800000, 0xb0011114);
	writel(0x1800000, 0xb0011128);
	/* PB06 (MAC TX clock) input with pull-down, less clock coupling */
	writel(0x40, 0xb0011118);
	writel(0x40, 0xb0011124);
	/* MSC0 pins drive low by default, against their leakage */
	writel(0x3f, 0xb0011018);
	writel(0x3f, 0xb0011024);
	writel(0x3f, 0xb0011038);
	writel(0x3f, 0xb0011048);
#elif defined(CONFIG_T40) || defined(CONFIG_A1)
#ifdef CONFIG_A1
	if (!a1_params_init())
		return -ENODEV;
#endif
	/* GPIO port A PA00-PA22 at 1.8 V, as the vendor boards do */
	writel(0x1, GPIO_BASE + PXGPDCRS);
#elif defined(CONFIG_T41)
	/* The T41 vendor board leaves PA06-PA19 at their default, 1.8 V */
#elif defined(CONFIG_T31) && !defined(CONFIG_T31A) && !defined(CONFIG_T31AL)
	/* PA25/PA26 (flash IO2/IO3) inputs without pulls, except on the
	 * quad-capable T31A/T31AL */
	gpio_direction_input(25);
	gpio_direction_input(26);
	gpio_disable_pull_down(25);
	gpio_disable_pull_up(25);
	gpio_disable_pull_down(26);
	gpio_disable_pull_up(26);
#endif
	return 0;
}

#ifdef CONFIG_A1
/* The default is the 256 MiB parts'; RAM past 256 MiB is at 0x30000000 */
static void a1_memory_env(void)
{
	const char *os = env_get("osmem"), *rm = env_get("rmem");
	char buf[40];

	if (!os || strcmp(os, OPENIPC_OSMEM) || !rm || strcmp(rm, OPENIPC_RMEM))
		return;
	if (pddr_params->ram_mib < 256) {
		env_set("osmem", A1L_OSMEM);
		env_set("rmem", A1L_RMEM);
	} else if (pddr_params->ram_mib > 256) {
		snprintf(buf, sizeof(buf), "255M@0 mem=%uM@0x30000000",
			 (unsigned int)pddr_params->ram_mib - 256);
		env_set("osmem", buf);
	}
}
#endif

int misc_init_r(void)
{
#ifdef CONFIG_A1
	/* U-Boot has relocated: point at the values' copy there */
	a1_params_init();
	a1_memory_env();
#endif
#if defined(CONFIG_T23) || defined(CONFIG_T31)
	/* used for usb_dete */
	gpio_enable_pull_up(GPIO_PB(24));	/* UART1 rx */
#endif
#if defined(CONFIG_T31)
	/* HiChip boards: SD card power */
	gpio_request(62, "hichip_mmc_enable");
	gpio_direction_output(62, 0);
#endif
	return 0;
}

/*
 * Builds of this tree before soc became the family named everything after
 * the target: soc=t31n, urfile=rootfs.squashfs.t31n and so on, which no
 * OpenIPC release publishes. A saved environment keeps those over the new
 * defaults, so put each value back to its default where it is exactly what
 * that build wrote (the default with the target in place of the family);
 * a value anyone edited is left alone. Once, before the recovery uses them.
 */
static void soc_family_migrate(void)
{
	static const char *const names[] = {
		"soc", "board", "nfsroot", "urfile", "fwfile",
	};
	const char *fam = CONFIG_PRODUCT_SOC, *model = CONFIG_PRODUCT_SOCMODEL;
	size_t flen = strlen(fam);
	char def[128], old[128];
	const char *s;
	bool changed = false;
	int i;

	if ((gd->flags & GD_FLG_ENV_DEFAULT) || !strcmp(fam, model))
		return;
	for (i = 0; i < ARRAY_SIZE(names); i++) {
		s = env_get_default(names[i]);
		if (!s || strlen(s) < flen || strlen(s) >= sizeof(def))
			continue;
		strcpy(def, s);
		if (strcmp(def + strlen(def) - flen, fam))
			continue;
		snprintf(old, sizeof(old), "%.*s%s",
			 (int)(strlen(def) - flen), def, model);
		s = env_get(names[i]);
		if (s && !strcmp(s, old)) {
			env_set(names[i], def);
			changed = true;
		}
	}
	if (!changed)
		return;
	if (!env_get("socmodel"))
		env_set("socmodel", model);
	printf("soc: %s environment moved to the %s family names\n",
	       model, fam);
	env_save();
}

/* The top of rmem, kept: 32 KiB for ramoops, then the boot counter's page */
#define ISVP_KEEP_SIZE		0x9000
#define ISVP_RAMOOPS_SIZE	0x8000

/* rmem=<size>@<base>, the vendor's media memory, both in whole pages */
static bool parse_rmem(const char *s, ulong *base, ulong *size, char **endp)
{
	*size = ustrtoul(s, endp, 0);
	if (**endp != '@')
		return false;
	*base = ustrtoul(*endp + 1, endp, 0);
	return *size > ISVP_KEEP_SIZE && !((*base | *size) & (SZ_4K - 1)) &&
	       *base < gd->ram_size && *size <= gd->ram_size - *base;
}

static ulong rmem_keep_base(const char *s, char **endp)
{
	ulong base, size;

	if (!parse_rmem(s, &base, &size, endp))
		return 0;
	return CONFIG_SYS_SDRAM_BASE + base + size - ISVP_KEEP_SIZE;
}

/* The kept block at the top of ${rmem}, above U-Boot */
static ulong isvp_keep_base(void)
{
	const char *s = env_get("rmem");
	char *e;
	ulong k;

	if (!s)
		return 0;
	k = rmem_keep_base(s, &e);
	return k && !*e && k >= gd->ram_top ? k : 0;
}

static ulong isvp_bootcount_word(void)
{
	ulong k = isvp_keep_base();

	return k ? k + ISVP_RAMOOPS_SIZE : 0;
}

void bootcount_store(ulong a)
{
	ulong w = isvp_bootcount_word();

	if (w)
		writel((CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000) | (a & 0xffff),
		       (void *)CKSEG1ADDR(w));
}

ulong bootcount_load(void)
{
	ulong w = isvp_bootcount_word();
	u32 v;

	if (!w)
		return 0;
	v = readl((void *)CKSEG1ADDR(w));
	if ((v & 0xffff0000) != (CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000))
		return 0;
	return v & 0xffff;
}

/* KSEG0 reaches 256 MiB; U-Boot stays under the default rmem's kept block */
ulong board_get_usable_ram_top(ulong total_size)
{
	ulong top = min_t(ulong, gd->ram_top, CONFIG_SYS_SDRAM_BASE + SZ_256M);
	char *e;
	ulong k = rmem_keep_base(OPENIPC_RMEM, &e);

#ifdef CONFIG_A1
	if (!k)
		k = rmem_keep_base(A1L_RMEM, &e);
#endif

	return k && k < top ? k : top;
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

/* The block comes off the kernel's rmem= and the kernel is told where it is */
int board_fixup_cmdline(char *buf, int maxlen)
{
	ulong k = isvp_keep_base();
	ulong base, size, pk = k - CONFIG_SYS_SDRAM_BASE;
	char bc[96], arg[40], *r, *e;
	int bl, al, len;

	if (!k)
		return 0;
	bl = snprintf(bc, sizeof(bc), "bootcount=0x%lx", pk + ISVP_RAMOOPS_SIZE);
	r = find_arg(buf, bc);
	if (r && (!r[bl] || r[bl] == ' '))
		return 0;
	bl += snprintf(bc + bl, sizeof(bc) - bl,
		       " ramoops.mem_address=0x%lx ramoops.mem_size=0x%x",
		       pk, ISVP_RAMOOPS_SIZE);
	r = find_arg(buf, "rmem=");
	len = strlen(buf);
	if (r && !find_arg(buf, "bootcount=") && !find_arg(buf, "ramoops.") &&
	    parse_rmem(r + 5, &base, &size, &e) && (!*e || *e == ' ') &&
	    CONFIG_SYS_SDRAM_BASE + base + size - ISVP_KEEP_SIZE == k) {
		al = snprintf(arg, sizeof(arg), "rmem=%luK@0x%lx",
			      (size - ISVP_KEEP_SIZE) >> 10, base);
		if (len - (e - r) + al + 1 + bl < maxlen) {
			memmove(r + al, e, strlen(e) + 1);
			memcpy(r, arg, al);
			strcat(buf, " ");
			strcat(buf, bc);
			return 0;
		}
	}
	printf("bootcount: no rmem= ending at 0x%lx to take it from, dropped\n",
	       pk + ISVP_KEEP_SIZE);
	writel(0, (void *)CKSEG1ADDR(k + ISVP_RAMOOPS_SIZE));
	return 0;
}

/*
 * After the network: board_eth_init() powers the SD card on the cameras
 * without an Ethernet PHY, and the vendor U-Boot ran its SD update only
 * after eth_initialize() too.
 */
int last_stage_init(void)
{
	soc_family_migrate();
	openipc_helper();
	return 0;
}

#if defined(CONFIG_JZ_MMC) || defined(CONFIG_JZ_SDHCI)
int board_mmc_init(struct bd_info *bd)
{
	jz_mmc_init();
	return 0;
}
#endif

#ifdef CONFIG_A1_XGMAC
int board_eth_init(struct bd_info *bis)
{
	return a1_xgmac_initialize(bis);
}
#endif

#ifdef CONFIG_JZ_GMAC
int board_eth_init(struct bd_info *bis)
{
	int ret = jz_net_initialize(bis);

	if (ret >= 0) {
#if !defined(CONFIG_T40) && !defined(CONFIG_T41)
		/*
		 * A PHY that answers means Ethernet, whatever an earlier boot
		 * decided: one probe that missed it (a cold boot racing the
		 * PHY's reset) set the nogmac below, and the first boot's save
		 * of the default environment kept it, so the kernel disabled
		 * the GMAC on every boot after (OpenIPC/firmware#1885). Only
		 * the nogmac this code set, marked nogmac_auto, is dropped: one
		 * the owner set (the Wi-Fi-only profiles in OpenIPC/builder)
		 * stays.
		 */
		const char *extras = env_get("extras");

		if (env_get("nogmac_auto") && extras && !strcmp(extras, "nogmac")) {
			env_set("extras", NULL);
			env_set("nogmac_auto", NULL);
		}
#endif
		return ret;
	}

	/* No Ethernet PHY: a camera that uses these pins otherwise */
#if defined(CONFIG_T20)
	/* Wyze V2: USB and SD card power, SD card detect pulse */
	gpio_request(47, "wyze_usb_enable");
	gpio_direction_output(47, 0);
	gpio_request(43, "wyze_cd_enable");
	gpio_direction_output(43, 1);
	gpio_request(48, "wyze_mmc_enable");
	gpio_direction_output(48, 0);
	udelay(1000);
	gpio_direction_output(43, 0);
#elif defined(CONFIG_T31)
	/* PPS */
	gpio_request(61, "pps_mmc_enable");
	gpio_direction_output(61, 0);
	/* Wyze V3 */
	gpio_request(48, "wyze_mmc_enable");
	gpio_direction_output(48, 0);
#endif
#if !defined(CONFIG_T40) && !defined(CONFIG_T41)
	/*
	 * A Wi-Fi camera: "nogmac" leaves the GMAC out of the T10-T31
	 * kernels (arch/mips/xburst/soc-txx/common/platform.c). The
	 * T40 and T41 are left out: jz_net_initialize() cannot tell a
	 * missing PHY there.
	 */
	if (!env_get("extras")) {
		env_set("extras", "nogmac");
		env_set("nogmac_auto", "1");
	}
#endif
	return ret;
}
#endif /* CONFIG_JZ_GMAC */

int checkboard(void)
{
	printf("Board: ISVP (Ingenic XBurst %s SoC)\n", CONFIG_PRODUCT_SOCMODEL);
	return 0;
}

#endif /* !CONFIG_SPL_BUILD */

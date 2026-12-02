// SPDX-License-Identifier: GPL-2.0+
/*
 * XM8520D (4-channel AHD DVR, kernel machine "xm580") PLL and DDR bring-up,
 * from its vendor U-Boot 2014.04 (the AHB88X04R-MH build of March 2022 and
 * the AHB88X04R-LM-V3 build of January 2026 run the same code): the XM530's
 * clock block and uPCTL, with other PLL values, one PLL a board strap picks,
 * and DDR3 on four byte lanes. One program serves the 128 MiB (LM) and the
 * 256 MiB (MH) boards; dram_init() finds the size.
 *
 * Called from lowlevel_init on the SRAM stack, running from flash: no
 * global data and no writes to .data or .bss.
 */

#include <common.h>
#include <asm/io.h>
#include <asm/arch/xm.h>

#define SYS(off)		(XM_SYS_BASE + (off))
#define DDRC(off)		(XM_DDRC_BASE + (off))

static void wait_locked(ulong reg)
{
	while (!(readl(reg) & XM_PLL_LOCKED))
		;
}

static void pll_set(ulong reg, u32 val)
{
	writel(val, reg);
	wait_locked(reg);
}

void xm_pll_init(void)
{
	u32 pll18 = 0x12046406;

	writel(1, XM_SC_LOCK);
	writel(0x01110100, SYS(0x28));
	writel(0x000f0f0f, SYS(0x30));
	writel(0x1f, SYS(0x34));
	writel(0x1f, SYS(0x38));
	writel(0x1002, SYS(0x68));
	pll_set(SYS(0x08), 0x12041903);
	writel(0, SYS(0x50));

	/*
	 * The PLL at +0x18: the vendor writes one setting, then reads a
	 * board strap on the pad at GPIO +0x408 (after setting it to 0x1000)
	 * and keeps that setting only when bit 13 reads 1.
	 */
	writel(pll18, SYS(0x18));
	writel(0x1000, XM_GPIO_BASE + 0x408);
	if (!(readl(XM_GPIO_BASE + 0x408) & 0x2000))
		pll18 = 0x12046408;
	pll_set(SYS(0x18), pll18);

	writel(0xabababab, SYS(0x3C));
	writel(0x01034b4b, SYS(0x40));
	writel(0x7f7f5757, SYS(0x44));
	writel(0x41064106, SYS(0x6C));
	writel(0x40060000, SYS(0x70));
	writel(0x4106, SYS(0x74));
	pll_set(SYS(0x10), 0x12044a44);
	writel(0x0003001e, SYS(0x54));
	writel(0x090e5908, SYS(0x58));
	pll_set(SYS(0x20), 0x12046005);
	writel(0, SYS(0x64));
	writel(0x1103, SYS(0x68));
	writel(0x0003011e, SYS(0x54));
	writel(XM_SC_ST_NORMAL, XM_SC_CTRL);
	writel(0, XM_SC_LOCK);
}

/* DDR3 on four byte lanes, the XM550's controller set-up otherwise */
void xm_ddr_init(void)
{
	int i;

	writel(0, 0x10090004);			/* as the vendor, first */
	writel(0x01, XM_SYS_SOFT_RSTEN);	/* unlock reset */
	writel(0x00, XM_DDR_RSTN);
	xm_early_udelay(1);
	writel(0x21, DDRC(0x0C4));	/* auto refresh on */
	writel(0xFA, DDRC(0x018));	/* row[7:4], col[3:0] */
	writel(0x03, DDRC(0x01C));	/* bank size */
	writel(0x04, DDRC(0x0C0));	/* DDR3 */
	writel(0x10, DDRC(0x1004));	/* PHY: BL8, DDR3 */
	writel(0xC0, DDRC(0x280));	/* TREF */
	writel(0x0A, DDRC(0x284));	/* TRCD */
	writel(0x15, DDRC(0x288));	/* TRC */
	writel(0x1C, DDRC(0x28C));	/* TRAS */
	writel(0x0C, DDRC(0x290));	/* TRP */
	writel(0x58, DDRC(0x294));	/* TRFC */
	writel(0x07, DDRC(0x298));	/* TRTP */
	writel(0x0C, DDRC(0x29C));	/* TWR */
	writel(0x08, DDRC(0x2A0));	/* TWTR */
	writel(0x1C, DDRC(0x2A4));	/* TWRPDEN */
	writel(0x1B, DDRC(0x2A8));	/* TRDPDEN */
	writel(0x70, DDRC(0x2B8));	/* MR0: CL */
	writel(0x04, DDRC(0x2C0));	/* MR1: AL, RTT_NOM, drive */
	writel(0x18, DDRC(0x2C8));	/* MR2: CWL */
	writel(0x18, DDRC(0x2B4));	/* ODT on, TRRD */
	writel(0x0B, DDRC(0x1014));	/* PHY_CL */
	writel(0x00, DDRC(0x1018));	/* PHY_AL */
	writel(0x08, DDRC(0x101C));	/* PHY_CWL */
	writel(0x03, DDRC(0x10A8));	/* PHY DQ width */
	writel(0x10, DDRC(0x000));
	writel(0x44, DDRC(0x020));	/* outstanding, channels 1/2 */
	writel(0x44, DDRC(0x024));	/* outstanding, channels 3/4 */
	writel(0x23, DDRC(0x040));	/* channel 1/2 priority */
	writel(0x02, DDRC(0x044));	/* channel 3/4 priority */
	writel(0x06, DDRC(0x060));	/* group 1 */
	writel(0x00, DDRC(0x068));	/* group 2 */
	writel(0xA8, DDRC(0x0A0));	/* exclusive access */

	/* {axibus, phyclkdiv, sys}_rstn, then PHY and controller init */
	writel(0x02, XM_DDR_RSTN);
	xm_early_udelay(1);
	writel(0x03, XM_DDR_RSTN);
	while ((readl(XM_DDR_RSTN) & 0x03) != 0x03)
		;
	writel(0x00, DDRC(0x0C8));
	while (readl(DDRC(0x0F4)) != 1)
		;
	xm_early_udelay(200);
	writel(0x01, DDRC(0x0C8));
	while (readl(DDRC(0x0F8)) != 1)
		;
	xm_early_udelay(1);

	/* RX calibration, auto-refresh off while it runs */
	writel(0x01, DDRC(0x0C4));
	writel(0xa1, DDRC(0x1008));
	while (readl(DDRC(0x10B8)) != readl(DDRC(0x10A8)))
		;
	writel(0xa0, DDRC(0x1008));
	writel(0x21, DDRC(0x0C4));

	/* RX DLL and DQS deskew, four lanes */
	for (i = 0; i < 2; i++) {
		writel(0x05, DDRC(0x11C4 + i * 0x100));
		writel(0x35, DDRC(0x11D8 + i * 0x100));
	}
	writel(0x08, DDRC(0x1448));
	writel(0x08, DDRC(0x149C));
	writel(0x08, DDRC(0x1508));
	writel(0x08, DDRC(0x155C));

	writel(0x07, XM_DDR_RSTN);
	xm_early_udelay(1);
	writel(0x00, XM_SYS_SOFT_RSTEN);	/* lock reset */
}

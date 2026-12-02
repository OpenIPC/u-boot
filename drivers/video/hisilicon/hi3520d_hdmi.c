// SPDX-License-Identifier: GPL-2.0+
/*
 * HDMI for the boot logo on the Hi3520D dies (Hi3520DV100, Hi3520DV200,
 * Hi3515AV100), the die they came from, Hi3521V100/Hi3520AV100
 * ("godarm"), the Hi3521A die (Hi3521A, Hi3520DV300) and the Hi3531A:
 * start the SoC's HDMI transmitter on what the VO sends it, in HDMI mode
 * with an AVI InfoFrame, and stop it before Linux.
 *
 * Copyright (c) 2026 OpenIPC
 *
 * Written from public sources only, not from the vendor's HDMI driver:
 *
 * - The transmitter is a Silicon Image SiI9134-class core at 0x201f0000:
 *   byte registers on a 4-byte stride, the first I2C page (0x72 on the
 *   discrete chip) at +0x000, the second (0x7a) at +0x400, a PHY block at
 *   +0x1800 (OpenIPC qemu-bench, hw/misc/hisi-hdmitx.c, hisi-hdmi-sii9134).
 * - The same Silicon Image core, on the same 4-byte stride, is TI's OMAP4
 *   HDMI core; Linux's drivers/gpu/drm/omapdrm/dss/hdmi4_core.[ch] (GPL)
 *   give the register offsets and fields used here: SRST, SYS_CTRL1,
 *   SYS_STAT, VID_ACEN, VID_MODE, TMDS_CTRL, and on the second page
 *   HDMI_CTRL, DPD, PB_CTRL1 and the AVI InfoFrame buffer; and the order
 *   (soft reset held while the video path is set, HDMI mode with 24-bit
 *   packets, the InfoFrame sent with enable + repeat).
 * - TMDS_CCTRL (0x80): TMDS_OE bit 4 from Linux's
 *   drivers/gpu/drm/bridge/sii9234.c and sil-sii8620.h (GPL), LVBIAS bit 2
 *   ("set to 1 after reset") from the SiI9134 data sheet (SiI-DS-0193-F,
 *   TMDS DC specifications); the power-down bits PD#, PDTOT#, PDIDCK#
 *   from the same data sheet's power modes.
 * - The PHY writes, SYS_CTRL1's latch edge and the VO side (the HDMI
 *   clocks and reset in CRG PERCTL15, the pin mux, VOMUX feeding DHD0's
 *   RGB888 to HDMI) are HiSilicon's, from the VO driver in hi3520d/
 *   (vou_hal.c, its HDMI_AV_Config_sep() and the SYS_HAL_* functions).
 *   That function names 0x205d18xx for the PHY values, but it is never
 *   called, and its own HDMI_REGS_ADDR and the shipped vendor kernel module
 *   (hi3520D_hdmi.ko in OpenIPC/firmware, whose addresses, PHY included,
 *   are all 0x201fxxxx: an address seen in the binary, nothing of its code)
 *   put the block at 0x201f0000; so the values go to TX_PHY here.
 * - On godarm the core is at 0x205d0000: HDMI_REG_BASE in its 3.0.y
 *   kernel's mach-godarm platform.h, HDMI_REGS_ADDR in its VO driver
 *   (godarm/vou_hal.c, whose HDMI_AV_Config_sep() writes the same PHY
 *   values at 0x205d18xx, the PHY's offset here). Its VO driver releases
 *   the transmitter's reset with PERCTL15 = 0x4c, not 0x0c; the rest of
 *   the sequence is the Hi3520D's.
 * - The AVI InfoFrame layout is CEA-861-D's.
 * - Hi3535: the same core, at 0x20100000 (the Hi3535 data sheet's memory
 *   map, "HDMI register"; its vendor hi3535_hdmi.ko reads 0x20101804 and
 *   0x201004bc, the PHY's second register and HDMI_CTRL: addresses seen in
 *   the binary, nothing of its code), so the same PHY values. Its clocks
 *   are PERI_CRG15 bits 2 (bus) and 3 (pixel), from the data sheet; the VO
 *   driver in hi3535/ only releases the resets. Its VO feeds HDMI YCbCr
 *   4:4:4 on a 30-bit bus with no CSC on that interface (hi3535/vou_drv.c),
 *   so the transmitter takes 10-bit components and sends YCbCr 4:4:4,
 *   BT.709, which the InfoFrame says.
 *
 * The Hi3521A die has the same transmitter at 0x13010000:
 *
 * - The Hi3521A/Hi3520DV300 data sheet (Issue 02) maps "HDMI register"
 *   at 0x1301_0000, 64 KB, and its PERI_CRG14 (CRG+0x38) holds the HDMI
 *   TX clocks (bus, CEC, ID, MHL, OS, AS: all on at reset, 0x3f) and
 *   its two soft resets (bits 8, 9), which HiSilicon's VO driver here
 *   (hi3521a/vou_hal.c, SYS_HAL_HdmiResetSel()) releases when start_vo
 *   is given VO_INTF_HDMI.
 * - The SDK carries one Silicon Image driver for the Hi3520D and this
 *   die, and the shipped hi3521a_hdmi.ko reaches the PHY at
 *   0x13011800..0x13011818 (addresses seen in the binary, nothing of its
 *   code): the Hi3520D's +0x1800. The register pages are taken to sit as
 *   on the Hi3520D, and the PHY values are the Hi3520D's; on this die
 *   they are the least certain part of all.
 *
 * The Hi3531A has it too, at 0x13010000:
 *
 * - Its vendor U-Boot's tree carries the same Silicon Image driver for it
 *   (product/hiosd/hdmi/hi3531a, HDMI_PHY_BASE_ADDR 0x13010000), and the
 *   shipped hi3531a_hdmi.ko reaches the PHY at 0x13011804..0x13011818
 *   (addresses seen in the binary, nothing of its code): the Hi3521A's
 *   +0x1800, so the same PHY values, as uncertain as there.
 * - Its clocks and resets are CRG42 (CRG+0xa8), which its VO driver
 *   (hi3531a/vou_hal.c) names CRG_PERCTL15 and uses only for the HDMI
 *   clock's source device (bit 15, set by start_vo for VO_INTF_HDMI). The
 *   other bits are the ones the closed hi3531a_sys.ko exports helpers for
 *   (SYS_HAL_HdmiBusClkEn bit 0, SYS_HAL_HdmiPixelClkEn bits 0-5 and 14,
 *   SYS_HAL_HdmiResetSel bits 8 and 9; register and bit numbers read from
 *   the binary, nothing of its code): clocks on, resets released here.
 * - Its VO feeds HDMI the device's YCbCr with no CSC on that interface
 *   (hi3531a/vou_drv.c configures one for VGA only) and clips it to
 *   10 bits, as the Hi3535's does, so it is driven the Hi3535's way.
 *
 * Every wait is bounded and nothing depends on a monitor: no EDID, no
 * HDCP, no audio. The mode goes out as RGB 4:4:4, full range, with the
 * mode's CEA-861 VIC (0 for the VESA modes).
 */
#include <common.h>
#include <time.h>
#include <asm/io.h>
#include <linux/delay.h>
#include <linux/errno.h>

#if defined(CONFIG_TARGET_HI3535)
#include <asm/arch/platform.h>
#define TX_BASE		HDMI_REG_BASE
#define HDMI_IN_YCBCR444
#define HDMI_CRG	0x2003003c	/* PERI_CRG15 */
#define  HDMI_CRG_CKEN	(BIT(2) | BIT(3))	/* bus, pixel */
#elif defined(CONFIG_TARGET_HI3521V100_FAMILY)
#define TX_BASE		0x205d0000
#elif defined(CONFIG_TARGET_HI3521A_FAMILY)
#define TX_BASE		0x13010000
#elif defined(CONFIG_TARGET_HI3531A)
#define TX_BASE		0x13010000
#define HDMI_IN_YCBCR444
#define HDMI_CRG	0x120400a8	/* CRG42 */
#define  HDMI_CRG_CKEN	(BIT(14) | GENMASK(5, 0))	/* bus, pixel */
#define  HDMI_CRG_SRST	(BIT(8) | BIT(9))
#else
#define TX_BASE		0x201f0000
#endif
#define TX_P0(r)	(TX_BASE + (r) * 4)		/* I2C page 0x72 */
#define TX_P1(r)	(TX_BASE + 0x400 + (r) * 4)	/* I2C page 0x7a */
#define TX_PHY(r)	(TX_BASE + 0x1800 + (r) * 4)

/* page 0 */
#define DEV_IDL		0x02
#define DEV_IDH		0x03
#define SRST		0x05
#define  SRST_SWRST		BIT(0)
#define SYS_CTRL1	0x08
#define  SYS_CTRL1_PD_N		BIT(0)	/* 0: powered down */
#define  SYS_CTRL1_EDGE		BIT(1)	/* 1: latch on the rising edge */
#define  SYS_CTRL1_BSEL		BIT(2)	/* 24-bit bus */
#define  SYS_CTRL1_HEN		BIT(4)	/* HSYNC follows the input */
#define  SYS_CTRL1_VEN		BIT(5)	/* VSYNC follows the input */
#define SYS_STAT	0x09
#define  SYS_STAT_P_STABLE	BIT(0)	/* input pixel clock stable */
#define  SYS_STAT_HPD		BIT(1)
#define DE_CTRL		0x33
#define  DE_CTRL_DE_GEN		BIT(6)
#define VID_ACEN	0x49
#define  VID_ACEN_WIDE_BUS	GENMASK(7, 6)	/* 0: 8 bits a component */
#define VID_MODE	0x4a			/* CSC, up-sampling, demux,
						   dither: all off */
#define TMDS_CCTRL	0x80
#define  TMDS_CCTRL_LVBIAS	BIT(2)
#define  TMDS_CCTRL_TMDS_OE	BIT(4)
#define TMDS_CTRL	0x82
#define  TMDS_CTRL_TCLKSEL	GENMASK(6, 5)	/* 1: TMDS clock = 1x IDCK */

/* page 1 */
#define HDMI_CTRL	0x2f
#define  HDMI_CTRL_HDMI		BIT(0)	/* 0: DVI */
#define  HDMI_CTRL_PKT_24BPP	(4 << 3)
#define DPD		0x3d
#define  DPD_ON			0x07	/* PDTOT#, PDOSC#, PDIDCK#: all on */
#define PB_CTRL1	0x3e
#define  PB_CTRL1_AVI_RPT	BIT(0)
#define  PB_CTRL1_AVI_EN	BIT(1)
#define AVI_IF		0x40		/* type, version, length, checksum,
					   13 data bytes */

#define P_STABLE_MS	100

static void p0_write(int r, u8 v)
{
	writel(v, TX_P0(r));
}

static u8 p0_read(int r)
{
	return readl(TX_P0(r)) & 0xff;
}

static void p0_clrset(int r, u8 clr, u8 set)
{
	p0_write(r, (p0_read(r) & ~clr) | set);
}

static void p1_write(int r, u8 v)
{
	writel(v, TX_P1(r));
}

/*
 * The AVI InfoFrame (CEA-861-D 6.4): RGB, active format = picture, the
 * picture's aspect (0 none, 1 4:3, 2 16:9), full-range RGB, the VIC.
 */
static void hdmi_avi(int vic, int aspect)
{
	u8 f[17] = {
		0x82, 0x02, 13, 0,		/* AVI, version 2, length */
#ifdef HDMI_IN_YCBCR444
		0x50,				/* Y = YCbCr 4:4:4, A0 = 1 */
		0x80 | (aspect & 3) << 4 | 0x08, /* C = BT.709, M, R */
		0x00,				/* Q: by the YQ default */
#else
		0x10,				/* Y = RGB, A0 = 1 */
		(aspect & 3) << 4 | 0x08,	/* M, R = as the picture */
		0x08,				/* Q = full range */
#endif
		vic & 0x7f,
	};
	u8 sum = 0;
	int i;

	for (i = 0; i < sizeof(f); i++)
		sum += f[i];
	f[3] = -sum;

	p1_write(PB_CTRL1, 0);
	for (i = 0; i < sizeof(f); i++)
		p1_write(AVI_IF + i, f[i]);
	p1_write(PB_CTRL1, PB_CTRL1_AVI_EN | PB_CTRL1_AVI_RPT);
}

void hi3520d_hdmi_stop(void)
{
	p1_write(PB_CTRL1, 0);
	p0_clrset(TMDS_CCTRL, TMDS_CCTRL_TMDS_OE, 0);
	p0_clrset(SYS_CTRL1, SYS_CTRL1_PD_N, 0);
}

/*
 * Start HDMI on the timing VO's HD device already sends: start_vo with
 * VO_INTF_HDMI has released the transmitter's reset and enabled its bus and
 * pixel clocks (Hi3520D CRG PERCTL15 = 0x0c, 0x4c on godarm; Hi3521A
 * PERI_CRG14 bits 8, 9 cleared, its clocks on from reset; on the Hi3535
 * and the Hi3531A the clocks, and the Hi3531A's resets, are HDMI_CRG's
 * here) and routed the
 * device's RGB888 with its syncs and DE to it (VOMUX), so the TMDS clock is
 * the VO pixel clock.
 */
int hi3520d_hdmi_start(int vic, int aspect)
{
	ulong start;

#ifdef HDMI_CRG
#ifndef HDMI_CRG_SRST
#define HDMI_CRG_SRST	0
#endif
	clrsetbits_le32(HDMI_CRG, HDMI_CRG_SRST, HDMI_CRG_CKEN);
#endif
	debug("hdmi: id %02x%02x\n", p0_read(DEV_IDH), p0_read(DEV_IDL));

	p0_clrset(SRST, 0, SRST_SWRST);
	p1_write(DPD, DPD_ON);

	/* the PHY, as HiSilicon's HDMI_AV_Config_sep() sets it */
	writel(0x28, TX_PHY(0x01));
	writel(0x60, TX_PHY(0x08));
	writel(0xa9, TX_PHY(0x02));
	writel(0x40, TX_PHY(0x03));

	/*
	 * The input: 24-bit RGB with HSYNC, VSYNC and DE from the VO, latched
	 * as HiSilicon's HAL latches it (EDGE = 0); no DE generator, CSC,
	 * up-sampling or dither; TMDS clock = pixel clock.
	 */
	p0_write(SYS_CTRL1, SYS_CTRL1_VEN | SYS_CTRL1_HEN | SYS_CTRL1_BSEL |
		 SYS_CTRL1_PD_N);
	p0_clrset(DE_CTRL, DE_CTRL_DE_GEN, 0);
#ifdef HDMI_IN_YCBCR444
	p0_clrset(VID_ACEN, VID_ACEN_WIDE_BUS, 1 << 6);	/* 10 bits */
#else
	p0_clrset(VID_ACEN, VID_ACEN_WIDE_BUS, 0);
#endif
	p0_write(VID_MODE, 0);
	p0_clrset(TMDS_CTRL, TMDS_CTRL_TCLKSEL, 1 << 5);
	p1_write(HDMI_CTRL, HDMI_CTRL_PKT_24BPP | HDMI_CTRL_HDMI);

	p0_clrset(SRST, SRST_SWRST, 0);

	/* the packet registers need the pixel clock running */
	start = get_timer(0);
	while (!(p0_read(SYS_STAT) & SYS_STAT_P_STABLE)) {
		if (get_timer(start) > P_STABLE_MS) {
			hi3520d_hdmi_stop();
			return -ETIMEDOUT;
		}
		udelay(1000);
	}

	hdmi_avi(vic, aspect);
	p0_clrset(TMDS_CCTRL, 0, TMDS_CCTRL_LVBIAS | TMDS_CCTRL_TMDS_OE);
	debug("hdmi: VIC %d, %s\n", vic,
	      p0_read(SYS_STAT) & SYS_STAT_HPD ? "monitor" : "no monitor");
	return 0;
}

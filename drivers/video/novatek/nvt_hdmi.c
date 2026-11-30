// SPDX-License-Identifier: GPL-2.0+
/*
 * The NA51068 HDMI 1.4 transmitter (0xFD900000) on LCD310's output, for
 * the boot logo: RGB 4:4:4 in and out, HDMI mode with an AVI InfoFrame and
 * General Control Packets, no EDID, HDCP, CEC or audio.
 *
 * OpenIPC's own code, not the vendor's: the SDK's HDMI driver
 * (common/nvthdmi in its U-Boot, kdrv_videoout/hdmi in its HDAL) is
 * "All rights reserved" Novatek code. Written from:
 *  - NT9832x_DataSheet_Register_Map.pdf, "HDMI-TX": the controller's
 *    registers (system control, interrupts, the packet control, the AVI
 *    InfoFrame, the source selection);
 *  - CEA-861 for the InfoFrame;
 *  - for the PHY, which the data sheet leaves out (0x200-0x3FC and
 *    0x600-0x7FC, "reserved for IP-SBU HDMI PHY control registers
 *    0x00-0xFF", one byte a word), what the SDK's U-Boot writes there
 *    when it starts 720p, 1080p and 1024x768, observed from outside in
 *    qemu-bench's nt98323 machine (its register writes, with the
 *    registers reading as all zeros and as all ones to tell
 *    read-modify-writes from plain ones). The two TMDS clock ranges it
 *    has differ in five registers; the threshold between 74.25 and
 *    148.5 MHz is not known, 100 MHz is assumed.
 */
#include <common.h>
#include <time.h>
#include <asm/io.h>
#include <nvt_disp.h>

#define HDMI_BASE	0xFD900000

#define SYS_CTRL	0x000
#define  SYS_RESET	(BIT(2) | BIT(0))	/* pulsed at start: not in the data sheet */
#define  SYS_BIT4	BIT(4)			/* set at start: read-only "HDMI20_EN" there */
#define  PIXCLK_STABLE	BIT(12)
#define  IN_COMP_MASK	(0x3F << 24)
#define  IN_COMP_RGB	(0 << 24 | 1 << 26 | 2 << 28)	/* R, G, B as LCD310 sends */
#define INT_EN		0x024
#define  INT_RSEN	BIT(1)
#define  INT_ACR_OVR	BIT(5)
#define HDMI_CTRL	0x088
#define  HDMI_MODE	BIT(0)
#define PKT_CTRL	0x090
#define  AVI_RPT	BIT(0)
#define  AVI_EN		BIT(1)
#define  GCP_RPT	BIT(10)
#define  GCP_EN		BIT(11)
#define AVI_INFO	0x100			/* five words */
#define TOP_SRC		0x500			/* [1:0] 1: LCD310 */

#define PHY(n)		((n) < 0x80 ? 0x200 + 4 * (n) : 0x600 + 4 * ((n) - 0x80))

#define TMDS_HIGH_KHZ	100000

static void hdmi_w(u32 off, u32 val)
{
	writel(val, HDMI_BASE + off);
}

/* The PHY at the TMDS clock, as the SDK's U-Boot leaves it */
static void hdmi_phy(unsigned int pixclk_khz)
{
	bool hi = pixclk_khz > TMDS_HIGH_KHZ;
	static const u8 seq[][2] = {
		{ 0x30, 0x00 }, { 0x09, 0x43 }, { 0x05, 0x05 }, { 0x01, 0x01 },
		{ 0x07, 0x3C }, { 0x08, 0x00 }, { 0x07, 0x34 }, { 0x05, 0x05 },
		{ 0x06, 0x00 },
	};
	int i;

	for (i = 0; i < ARRAY_SIZE(seq); i++)
		hdmi_w(PHY(seq[i][0]), seq[i][1]);
	clrbits_le32(HDMI_BASE + PHY(0x00), BIT(4));
	hdmi_w(PHY(0x05), hi ? 0x05 : 0xC5);
	hdmi_w(PHY(0x08), hi ? 0x18 : 0x08);
	hdmi_w(PHY(0x01), 0x00);
	hdmi_w(PHY(0x0C), 0x0D);
	hdmi_w(PHY(0x7B), 0x00);
	hdmi_w(PHY(0x9D), 0x00);
	hdmi_w(PHY(0x9E), 0x00);
	hdmi_w(PHY(0x9F), 0x00);
	hdmi_w(PHY(0x08), hi ? 0x18 : 0x08);
	hdmi_w(PHY(0x98), hi ? 0x11 : 0x00);
	hdmi_w(PHY(0x99), 0x00);
	hdmi_w(PHY(0x0E), hi ? 0x01 : 0x00);
	hdmi_w(PHY(0x9B), hi ? 0x11 : 0x00);
	hdmi_w(PHY(0x7C), 0x0F);
	hdmi_w(PHY(0x9A), 0x00);
	hdmi_w(PHY(0x7C), 0x0F);
	hdmi_w(PHY(0x0D), 0xF8);
	hdmi_w(PHY(0x09), 0x43);
}

/* CEA-861 AVI InfoFrame v2: RGB, underscanned, the picture's aspect */
static void hdmi_avi(int vic, int aspect)
{
	/* type, version, length, checksum, 13 data bytes, padding */
	u8 f[20] = { 0x82, 2, 13, 0, 0x02, aspect << 4 | 8, 0, vic };
	u8 sum = 0;
	int i;

	for (i = 0; i < 4 + 13; i++)
		sum += f[i];
	f[3] = -sum;
	for (i = 0; i < 5; i++)
		hdmi_w(AVI_INFO + 4 * i, f[4 * i] | f[4 * i + 1] << 8 |
		       f[4 * i + 2] << 16 | f[4 * i + 3] << 24);
}

int nvt_hdmi_start(unsigned int pixclk_khz, int vic, int aspect)
{
	ulong start;

	setbits_le32(HDMI_BASE + SYS_CTRL, SYS_RESET);
	clrbits_le32(HDMI_BASE + SYS_CTRL, SYS_RESET);
	hdmi_phy(pixclk_khz);
	setbits_le32(HDMI_BASE + INT_EN, INT_RSEN | INT_ACR_OVR);
	setbits_le32(HDMI_BASE + SYS_CTRL, SYS_BIT4);
	hdmi_avi(vic, aspect);
	clrsetbits_le32(HDMI_BASE + TOP_SRC, 3, 1);
	clrsetbits_le32(HDMI_BASE + SYS_CTRL, IN_COMP_MASK, IN_COMP_RGB);

	/* the pixel clock from LCD310 */
	start = get_timer(0);
	while (!(readl(HDMI_BASE + SYS_CTRL) & PIXCLK_STABLE))
		if (get_timer(start) > 100)
			return -ETIMEDOUT;

	setbits_le32(HDMI_BASE + HDMI_CTRL, HDMI_MODE);
	setbits_le32(HDMI_BASE + PKT_CTRL, AVI_RPT | AVI_EN | GCP_RPT | GCP_EN);
	return 0;
}

/* The packets off, DVI mode, and the controller's reset pulsed again */
void nvt_hdmi_stop(void)
{
	clrbits_le32(HDMI_BASE + PKT_CTRL, AVI_RPT | AVI_EN | GCP_RPT | GCP_EN);
	clrbits_le32(HDMI_BASE + HDMI_CTRL, HDMI_MODE);
	clrbits_le32(HDMI_BASE + INT_EN, INT_RSEN | INT_ACR_OVR);
	setbits_le32(HDMI_BASE + SYS_CTRL, SYS_RESET);
	clrbits_le32(HDMI_BASE + SYS_CTRL, SYS_RESET);
}

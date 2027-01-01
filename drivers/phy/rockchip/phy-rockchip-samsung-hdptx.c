// SPDX-License-Identifier: GPL-2.0+
/*
 * Samsung HDMI/eDP transmitter combo PHY (HDPTX) of the RK3588, HDMI TMDS
 * mode only: what a boot logo on HDMI needs, up to the HDMI 1.4 rates
 * (340 MHz TMDS).
 *
 * The register sequences, the ROPLL table and the power sequencing are
 * Linux's drivers/phy/rockchip/phy-rockchip-samsung-hdptx.c (v6.18):
 *   Copyright (c) 2021-2022 Rockchip Electronics Co., Ltd.
 *   Copyright (c) 2024 Collabora Ltd.
 *   Author: Algea Cao <algea.cao@rock-chips.com>
 *   Author: Cristian Ciocaltea <cristian.ciocaltea@collabora.com>
 *
 * As there, the PHY's ROPLL is also a clock, the VOP2's "pll_hdmiphy0"
 * (clk_hdmiphy_pixel0): setting its rate, the TMDS character rate (the
 * pixel clock at 8 bits per colour), sets the PLL up; phy_power_on()
 * then starts the lanes. The clock is a child device named
 * hdmiphypll_clk<id>, the name mainline's clk_rk3588.c switches
 * DCLK_VOPn to the PHY's PLL for, as Rockchip's vendor U-Boot has it.
 */
#include <clk-uclass.h>
#include <dm.h>
#include <generic-phy.h>
#include <regmap.h>
#include <reset.h>
#include <syscon.h>
#include <dm/device_compat.h>
#include <dm/lists.h>
#include <asm/io.h>
#include <linux/bitfield.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/iopoll.h>

#define GRF_HDPTX_CON0			0x00
#define HDPTX_I_PLL_EN			BIT(7)
#define HDPTX_I_BIAS_EN			BIT(6)
#define HDPTX_I_BGR_EN			BIT(5)
#define HDPTX_MODE_SEL			BIT(0)
#define GRF_HDPTX_STATUS		0x80
#define HDPTX_O_PLL_LOCK_DONE		BIT(3)
#define HDPTX_O_PHY_CLK_RDY		BIT(2)
#define HDPTX_O_PHY_RDY			BIT(1)
#define HDPTX_O_SB_RDY			BIT(0)

/* the PHY's registers are bytes, one per 32-bit word */
#define HDPTX_REG(n)			((0x##n) * 4)
#define CMN_REG(n)			HDPTX_REG(n)
#define SB_REG(n)			HDPTX_REG(n)
#define LNTOP_REG(n)			HDPTX_REG(n)
#define LANE_REG(n)			HDPTX_REG(n)

#define ROPLL_SDM_EN_MASK		BIT(6)
#define ROPLL_SDM_NUM_SIGN_RBR_MASK	BIT(3)
#define ROPLL_SDC_N_RBR_MASK		GENMASK(2, 0)
#define PLL_PCG_POSTDIV_SEL_MASK	GENMASK(7, 4)
#define PLL_PCG_CLK_SEL_MASK		GENMASK(3, 1)
#define PLL_PCG_CLK_EN_MASK		BIT(0)

#define HDMI14_MAX_RATE			340000000

struct ropll_config {
	unsigned long long rate;
	u8 pms_mdiv;
	u8 pms_mdiv_afc;
	u8 pms_pdiv;
	u8 pms_refdiv;
	u8 pms_sdiv;
	u8 pms_iqdiv_rstn;
	u8 ref_clk_sel;
	u8 sdm_en;
	u8 sdm_rstn;
	u8 sdc_frac_en;
	u8 sdc_rstn;
	u8 sdm_clk_div;
	u8 sdm_deno;
	u8 sdm_num_sign;
	u8 sdm_num;
	u8 sdc_n;
	u8 sdc_num;
	u8 sdc_deno;
	u8 sdc_ndiv_rstn;
	u8 ssc_en;
	u8 ssc_fm_dev;
	u8 ssc_fm_freq;
	u8 ssc_clk_div_sel;
	u8 ana_cpp_ctrl;
	u8 ana_lpf_c_sel;
	u8 cd_tx_ser_rate_sel;
};

struct hdptx_reg_seq {
	u16 reg;
	u8 val;
};

#define REG_SEQ0(_reg, _val)	{ .reg = (_reg), .val = (_val) }

static const struct ropll_config ropll_tmds_cfg[] = {
	{ 594000000ULL, 124, 124, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 62, 1, 16, 5, 0,
	  1, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 371250000ULL, 155, 155, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 62, 1, 16, 5, 0,
	  1, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 297000000ULL, 124, 124, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 62, 1, 16, 5, 0,
	  1, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 162000000ULL, 135, 135, 1, 1, 3, 1, 1, 0, 1, 1, 1, 1, 4, 0, 3, 5, 5, 0x10,
	  1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 185625000ULL, 155, 155, 1, 1, 3, 1, 1, 1, 1, 1, 1, 1, 62, 1, 16, 5, 0,
	  1, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 154000000ULL, 193, 193, 1, 1, 5, 1, 1, 1, 1, 1, 1, 1, 193, 1, 32, 2, 1,
	  1, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 148500000ULL, 0x7b, 0x7b, 1, 1, 3, 1, 1, 1, 1, 1, 1, 1, 4, 0, 3, 5, 5,
	  0x10, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 146250000ULL, 122, 122, 1, 1, 3, 1, 1, 1, 1, 1, 1, 1, 244, 1, 16, 2, 1, 1,
	  1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 119000000ULL, 149, 149, 1, 1, 5, 1, 1, 1, 1, 1, 1, 1, 149, 1, 16, 2, 1, 1,
	  1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 106500000ULL, 89, 89, 1, 1, 3, 1, 1, 1, 1, 1, 1, 1, 89, 1, 16, 1, 0, 1,
	  1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 108000000ULL, 135, 135, 1, 1, 5, 1, 1, 0, 1, 0, 1, 1, 0x9, 0, 0x05, 0,
	  0x14, 0x18, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 85500000ULL, 214, 214, 1, 1, 11, 1, 1, 1, 1, 1, 1, 1, 214, 1, 16, 2, 1,
	  1, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 83500000ULL, 105, 105, 1, 1, 5, 1, 1, 1, 1, 1, 1, 1, 42, 1, 16, 1, 0,
	  1, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 92812500ULL, 155, 155, 1, 1, 7, 1, 1, 1, 1, 1, 1, 1, 62, 1, 16, 5, 0,
	  1, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 74250000ULL, 124, 124, 1, 1, 7, 1, 1, 1, 1, 1, 1, 1, 62, 1, 16, 5, 0,
	  1, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 65000000ULL, 162, 162, 1, 1, 11, 1, 1, 1, 1, 1, 1, 1, 54, 0, 16, 4, 1,
	  1, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 50250000ULL, 84, 84, 1, 1, 7, 1, 1, 1, 1, 1, 1, 1, 11, 1, 4, 5,
	  4, 11, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 33750000ULL, 0x70, 0x70, 1, 1, 0xf, 1, 1, 1, 1, 1, 1, 1, 0x2, 0, 0x01, 5,
	  1, 1, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 40000000ULL, 100, 100, 1, 1, 11, 1, 1, 0, 1, 0, 1, 1, 0x9, 0, 0x05, 0,
	  0x14, 0x18, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 27000000ULL, 0x5a, 0x5a, 1, 1, 0xf, 1, 1, 0, 1, 0, 1, 1, 0x9, 0, 0x05, 0,
	  0x14, 0x18, 1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
	{ 25175000ULL, 84, 84, 1, 1, 0xf, 1, 1, 1, 1, 1, 1, 1, 168, 1, 16, 4, 1, 1,
	  1, 0, 0x20, 0x0c, 1, 0x0e, 0, 0, },
};

static const struct hdptx_reg_seq rk_hdptx_common_cmn_init_seq[] = {
	REG_SEQ0(CMN_REG(0009), 0x0c),
	REG_SEQ0(CMN_REG(000a), 0x83),
	REG_SEQ0(CMN_REG(000b), 0x06),
	REG_SEQ0(CMN_REG(000c), 0x20),
	REG_SEQ0(CMN_REG(000d), 0xb8),
	REG_SEQ0(CMN_REG(000e), 0x0f),
	REG_SEQ0(CMN_REG(000f), 0x0f),
	REG_SEQ0(CMN_REG(0010), 0x04),
	REG_SEQ0(CMN_REG(0011), 0x00),
	REG_SEQ0(CMN_REG(0012), 0x26),
	REG_SEQ0(CMN_REG(0013), 0x22),
	REG_SEQ0(CMN_REG(0014), 0x24),
	REG_SEQ0(CMN_REG(0015), 0x77),
	REG_SEQ0(CMN_REG(0016), 0x08),
	REG_SEQ0(CMN_REG(0017), 0x00),
	REG_SEQ0(CMN_REG(0018), 0x04),
	REG_SEQ0(CMN_REG(0019), 0x48),
	REG_SEQ0(CMN_REG(001a), 0x01),
	REG_SEQ0(CMN_REG(001b), 0x00),
	REG_SEQ0(CMN_REG(001c), 0x01),
	REG_SEQ0(CMN_REG(001d), 0x64),
	REG_SEQ0(CMN_REG(001f), 0x00),
	REG_SEQ0(CMN_REG(0026), 0x53),
	REG_SEQ0(CMN_REG(0029), 0x01),
	REG_SEQ0(CMN_REG(0030), 0x00),
	REG_SEQ0(CMN_REG(0031), 0x20),
	REG_SEQ0(CMN_REG(0032), 0x30),
	REG_SEQ0(CMN_REG(0033), 0x0b),
	REG_SEQ0(CMN_REG(0034), 0x23),
	REG_SEQ0(CMN_REG(0035), 0x00),
	REG_SEQ0(CMN_REG(0038), 0x00),
	REG_SEQ0(CMN_REG(0039), 0x00),
	REG_SEQ0(CMN_REG(003a), 0x00),
	REG_SEQ0(CMN_REG(003b), 0x00),
	REG_SEQ0(CMN_REG(003c), 0x80),
	REG_SEQ0(CMN_REG(003e), 0x0c),
	REG_SEQ0(CMN_REG(003f), 0x83),
	REG_SEQ0(CMN_REG(0040), 0x06),
	REG_SEQ0(CMN_REG(0041), 0x20),
	REG_SEQ0(CMN_REG(0042), 0xb8),
	REG_SEQ0(CMN_REG(0043), 0x00),
	REG_SEQ0(CMN_REG(0044), 0x46),
	REG_SEQ0(CMN_REG(0045), 0x24),
	REG_SEQ0(CMN_REG(0046), 0xff),
	REG_SEQ0(CMN_REG(0047), 0x00),
	REG_SEQ0(CMN_REG(0048), 0x44),
	REG_SEQ0(CMN_REG(0049), 0xfa),
	REG_SEQ0(CMN_REG(004a), 0x08),
	REG_SEQ0(CMN_REG(004b), 0x00),
	REG_SEQ0(CMN_REG(004c), 0x01),
	REG_SEQ0(CMN_REG(004d), 0x64),
	REG_SEQ0(CMN_REG(004e), 0x14),
	REG_SEQ0(CMN_REG(004f), 0x00),
	REG_SEQ0(CMN_REG(0050), 0x00),
	REG_SEQ0(CMN_REG(005d), 0x0c),
	REG_SEQ0(CMN_REG(005f), 0x01),
	REG_SEQ0(CMN_REG(006b), 0x04),
	REG_SEQ0(CMN_REG(0073), 0x30),
	REG_SEQ0(CMN_REG(0074), 0x00),
	REG_SEQ0(CMN_REG(0075), 0x20),
	REG_SEQ0(CMN_REG(0076), 0x30),
	REG_SEQ0(CMN_REG(0077), 0x08),
	REG_SEQ0(CMN_REG(0078), 0x0c),
	REG_SEQ0(CMN_REG(0079), 0x00),
	REG_SEQ0(CMN_REG(007b), 0x00),
	REG_SEQ0(CMN_REG(007c), 0x00),
	REG_SEQ0(CMN_REG(007d), 0x00),
	REG_SEQ0(CMN_REG(007e), 0x00),
	REG_SEQ0(CMN_REG(007f), 0x00),
	REG_SEQ0(CMN_REG(0080), 0x00),
	REG_SEQ0(CMN_REG(0081), 0x09),
	REG_SEQ0(CMN_REG(0082), 0x04),
	REG_SEQ0(CMN_REG(0083), 0x24),
	REG_SEQ0(CMN_REG(0084), 0x20),
	REG_SEQ0(CMN_REG(0085), 0x03),
	REG_SEQ0(CMN_REG(0086), 0x01),
	REG_SEQ0(CMN_REG(0087), 0x0c),
	REG_SEQ0(CMN_REG(008a), 0x55),
	REG_SEQ0(CMN_REG(008b), 0x25),
	REG_SEQ0(CMN_REG(008c), 0x2c),
	REG_SEQ0(CMN_REG(008d), 0x22),
	REG_SEQ0(CMN_REG(008e), 0x14),
	REG_SEQ0(CMN_REG(008f), 0x20),
	REG_SEQ0(CMN_REG(0090), 0x00),
	REG_SEQ0(CMN_REG(0091), 0x00),
	REG_SEQ0(CMN_REG(0092), 0x00),
	REG_SEQ0(CMN_REG(0093), 0x00),
	REG_SEQ0(CMN_REG(009a), 0x11),
	REG_SEQ0(CMN_REG(009b), 0x10),
};

static const struct hdptx_reg_seq rk_hdptx_tmds_cmn_init_seq[] = {
	REG_SEQ0(CMN_REG(0008), 0x00),
	REG_SEQ0(CMN_REG(0011), 0x01),
	REG_SEQ0(CMN_REG(0017), 0x20),
	REG_SEQ0(CMN_REG(001e), 0x14),
	REG_SEQ0(CMN_REG(0020), 0x00),
	REG_SEQ0(CMN_REG(0021), 0x00),
	REG_SEQ0(CMN_REG(0022), 0x11),
	REG_SEQ0(CMN_REG(0023), 0x00),
	REG_SEQ0(CMN_REG(0024), 0x00),
	REG_SEQ0(CMN_REG(0025), 0x53),
	REG_SEQ0(CMN_REG(0026), 0x00),
	REG_SEQ0(CMN_REG(0027), 0x00),
	REG_SEQ0(CMN_REG(0028), 0x01),
	REG_SEQ0(CMN_REG(002a), 0x00),
	REG_SEQ0(CMN_REG(002b), 0x00),
	REG_SEQ0(CMN_REG(002c), 0x00),
	REG_SEQ0(CMN_REG(002d), 0x00),
	REG_SEQ0(CMN_REG(002e), 0x04),
	REG_SEQ0(CMN_REG(002f), 0x00),
	REG_SEQ0(CMN_REG(0030), 0x20),
	REG_SEQ0(CMN_REG(0031), 0x30),
	REG_SEQ0(CMN_REG(0032), 0x0b),
	REG_SEQ0(CMN_REG(0033), 0x23),
	REG_SEQ0(CMN_REG(0034), 0x00),
	REG_SEQ0(CMN_REG(003d), 0x40),
	REG_SEQ0(CMN_REG(0042), 0x78),
	REG_SEQ0(CMN_REG(004e), 0x34),
	REG_SEQ0(CMN_REG(005c), 0x25),
	REG_SEQ0(CMN_REG(005e), 0x4f),
	REG_SEQ0(CMN_REG(0074), 0x04),
	REG_SEQ0(CMN_REG(0081), 0x01),
	REG_SEQ0(CMN_REG(0087), 0x04),
	REG_SEQ0(CMN_REG(0089), 0x00),
	REG_SEQ0(CMN_REG(0095), 0x00),
	REG_SEQ0(CMN_REG(0097), 0x02),
	REG_SEQ0(CMN_REG(0099), 0x04),
	REG_SEQ0(CMN_REG(009b), 0x00),
};

static const struct hdptx_reg_seq rk_hdptx_common_sb_init_seq[] = {
	REG_SEQ0(SB_REG(0114), 0x00),
	REG_SEQ0(SB_REG(0115), 0x00),
	REG_SEQ0(SB_REG(0116), 0x00),
	REG_SEQ0(SB_REG(0117), 0x00),
};

static const struct hdptx_reg_seq rk_hdptx_tmds_lntop_highbr_seq[] = {
	REG_SEQ0(LNTOP_REG(0201), 0x00),
	REG_SEQ0(LNTOP_REG(0202), 0x00),
	REG_SEQ0(LNTOP_REG(0203), 0x0f),
	REG_SEQ0(LNTOP_REG(0204), 0xff),
	REG_SEQ0(LNTOP_REG(0205), 0xff),
};

static const struct hdptx_reg_seq rk_hdptx_tmds_lntop_lowbr_seq[] = {
	REG_SEQ0(LNTOP_REG(0201), 0x07),
	REG_SEQ0(LNTOP_REG(0202), 0xc1),
	REG_SEQ0(LNTOP_REG(0203), 0xf0),
	REG_SEQ0(LNTOP_REG(0204), 0x7c),
	REG_SEQ0(LNTOP_REG(0205), 0x1f),
};

static const struct hdptx_reg_seq rk_hdptx_common_lane_init_seq[] = {
	REG_SEQ0(LANE_REG(0303), 0x0c),
	REG_SEQ0(LANE_REG(0307), 0x20),
	REG_SEQ0(LANE_REG(030a), 0x17),
	REG_SEQ0(LANE_REG(030b), 0x77),
	REG_SEQ0(LANE_REG(030c), 0x77),
	REG_SEQ0(LANE_REG(030d), 0x77),
	REG_SEQ0(LANE_REG(030e), 0x38),
	REG_SEQ0(LANE_REG(0310), 0x03),
	REG_SEQ0(LANE_REG(0311), 0x0f),
	REG_SEQ0(LANE_REG(0316), 0x02),
	REG_SEQ0(LANE_REG(031b), 0x01),
	REG_SEQ0(LANE_REG(031f), 0x15),
	REG_SEQ0(LANE_REG(0320), 0xa0),
	REG_SEQ0(LANE_REG(0403), 0x0c),
	REG_SEQ0(LANE_REG(0407), 0x20),
	REG_SEQ0(LANE_REG(040a), 0x17),
	REG_SEQ0(LANE_REG(040b), 0x77),
	REG_SEQ0(LANE_REG(040c), 0x77),
	REG_SEQ0(LANE_REG(040d), 0x77),
	REG_SEQ0(LANE_REG(040e), 0x38),
	REG_SEQ0(LANE_REG(0410), 0x03),
	REG_SEQ0(LANE_REG(0411), 0x0f),
	REG_SEQ0(LANE_REG(0416), 0x02),
	REG_SEQ0(LANE_REG(041b), 0x01),
	REG_SEQ0(LANE_REG(041f), 0x15),
	REG_SEQ0(LANE_REG(0420), 0xa0),
	REG_SEQ0(LANE_REG(0503), 0x0c),
	REG_SEQ0(LANE_REG(0507), 0x20),
	REG_SEQ0(LANE_REG(050a), 0x17),
	REG_SEQ0(LANE_REG(050b), 0x77),
	REG_SEQ0(LANE_REG(050c), 0x77),
	REG_SEQ0(LANE_REG(050d), 0x77),
	REG_SEQ0(LANE_REG(050e), 0x38),
	REG_SEQ0(LANE_REG(0510), 0x03),
	REG_SEQ0(LANE_REG(0511), 0x0f),
	REG_SEQ0(LANE_REG(0516), 0x02),
	REG_SEQ0(LANE_REG(051b), 0x01),
	REG_SEQ0(LANE_REG(051f), 0x15),
	REG_SEQ0(LANE_REG(0520), 0xa0),
	REG_SEQ0(LANE_REG(0603), 0x0c),
	REG_SEQ0(LANE_REG(0607), 0x20),
	REG_SEQ0(LANE_REG(060a), 0x17),
	REG_SEQ0(LANE_REG(060b), 0x77),
	REG_SEQ0(LANE_REG(060c), 0x77),
	REG_SEQ0(LANE_REG(060d), 0x77),
	REG_SEQ0(LANE_REG(060e), 0x38),
	REG_SEQ0(LANE_REG(0610), 0x03),
	REG_SEQ0(LANE_REG(0611), 0x0f),
	REG_SEQ0(LANE_REG(0616), 0x02),
	REG_SEQ0(LANE_REG(061b), 0x01),
	REG_SEQ0(LANE_REG(061f), 0x15),
	REG_SEQ0(LANE_REG(0620), 0xa0),
};

static const struct hdptx_reg_seq rk_hdptx_tmds_lane_init_seq[] = {
	REG_SEQ0(LANE_REG(0312), 0x00),
	REG_SEQ0(LANE_REG(031e), 0x00),
	REG_SEQ0(LANE_REG(0412), 0x00),
	REG_SEQ0(LANE_REG(041e), 0x00),
	REG_SEQ0(LANE_REG(0512), 0x00),
	REG_SEQ0(LANE_REG(051e), 0x00),
	REG_SEQ0(LANE_REG(0612), 0x00),
	REG_SEQ0(LANE_REG(061e), 0x08),
	REG_SEQ0(LANE_REG(0303), 0x2f),
	REG_SEQ0(LANE_REG(0403), 0x2f),
	REG_SEQ0(LANE_REG(0503), 0x2f),
	REG_SEQ0(LANE_REG(0603), 0x2f),
	REG_SEQ0(LANE_REG(0305), 0x03),
	REG_SEQ0(LANE_REG(0405), 0x03),
	REG_SEQ0(LANE_REG(0505), 0x03),
	REG_SEQ0(LANE_REG(0605), 0x03),
	REG_SEQ0(LANE_REG(0306), 0x1c),
	REG_SEQ0(LANE_REG(0406), 0x1c),
	REG_SEQ0(LANE_REG(0506), 0x1c),
	REG_SEQ0(LANE_REG(0606), 0x1c),
};

enum rk_hdptx_reset {
	RST_APB = 0,
	RST_INIT,
	RST_CMN,
	RST_LANE,
	RST_MAX
};

static const char * const rk_hdptx_reset_names[RST_MAX] = {
	[RST_APB] = "apb",
	[RST_INIT] = "init",
	[RST_CMN] = "cmn",
	[RST_LANE] = "lane",
};

struct rk_hdptx_phy {
	void __iomem *regs;
	struct regmap *grf;
	struct reset_ctl rsts[RST_MAX];
	struct clk_bulk clks;
	int phy_id;
	/* the TMDS character rate the PLL runs at, 0 while it is off */
	unsigned long rate;
};

/* the PHYs by their register base, as Linux numbers them */
static const ulong rk3588_hdptx_phy_ids[] = { 0xfed60000, 0xfed70000 };

static void hdptx_write(struct rk_hdptx_phy *hdptx, u32 reg, u8 val)
{
	writel(val, hdptx->regs + reg);
}

static void hdptx_update_bits(struct rk_hdptx_phy *hdptx, u32 reg, u8 mask,
			      u8 val)
{
	clrsetbits_le32(hdptx->regs + reg, mask, val & mask);
}

static void hdptx_multi_write(struct rk_hdptx_phy *hdptx,
			      const struct hdptx_reg_seq *seq, int n)
{
	int i;

	for (i = 0; i < n; i++)
		hdptx_write(hdptx, seq[i].reg, seq[i].val);
}

#define hdptx_seq(hdptx, seq)	hdptx_multi_write(hdptx, seq, ARRAY_SIZE(seq))

static int hdptx_grf_poll(struct rk_hdptx_phy *hdptx, u32 mask, ulong us)
{
	u32 val;

	return regmap_read_poll_timeout(hdptx->grf, GRF_HDPTX_STATUS, val,
					(val & mask) == mask, 10, us / 1000 + 1);
}

static void rk_hdptx_pre_power_up(struct rk_hdptx_phy *hdptx)
{
	reset_assert(&hdptx->rsts[RST_APB]);
	udelay(20);
	reset_deassert(&hdptx->rsts[RST_APB]);

	reset_assert(&hdptx->rsts[RST_LANE]);
	reset_assert(&hdptx->rsts[RST_CMN]);
	reset_assert(&hdptx->rsts[RST_INIT]);

	regmap_write(hdptx->grf, GRF_HDPTX_CON0,
		     (HDPTX_I_PLL_EN | HDPTX_I_BIAS_EN | HDPTX_I_BGR_EN) << 16);
}

static int rk_hdptx_post_enable_pll(struct rk_hdptx_phy *hdptx)
{
	u32 val;

	val = (HDPTX_I_BIAS_EN | HDPTX_I_BGR_EN) << 16 |
	      HDPTX_I_BIAS_EN | HDPTX_I_BGR_EN;
	regmap_write(hdptx->grf, GRF_HDPTX_CON0, val);

	udelay(15);
	reset_deassert(&hdptx->rsts[RST_INIT]);

	udelay(15);
	regmap_write(hdptx->grf, GRF_HDPTX_CON0,
		     HDPTX_I_PLL_EN << 16 | HDPTX_I_PLL_EN);

	udelay(15);
	reset_deassert(&hdptx->rsts[RST_CMN]);

	/* Linux waits 400 us; a bound, not a delay */
	if (hdptx_grf_poll(hdptx, HDPTX_O_PHY_CLK_RDY, 2000)) {
		log_err("hdptx%d: PHY clock not ready\n", hdptx->phy_id);
		return -ETIMEDOUT;
	}

	return 0;
}

static int rk_hdptx_post_enable_lane(struct rk_hdptx_phy *hdptx)
{
	u32 val;

	reset_deassert(&hdptx->rsts[RST_LANE]);

	val = (HDPTX_I_BIAS_EN | HDPTX_I_BGR_EN) << 16 |
	      HDPTX_I_BIAS_EN | HDPTX_I_BGR_EN;
	regmap_write(hdptx->grf, GRF_HDPTX_CON0, val);

	if (hdptx_grf_poll(hdptx, HDPTX_O_PHY_RDY | HDPTX_O_PLL_LOCK_DONE,
			   20000)) {
		log_err("hdptx%d: PHY lanes not locked\n", hdptx->phy_id);
		return -ETIMEDOUT;
	}

	return 0;
}

static void rk_hdptx_phy_disable(struct rk_hdptx_phy *hdptx)
{
	reset_assert(&hdptx->rsts[RST_APB]);
	udelay(30);
	reset_deassert(&hdptx->rsts[RST_APB]);

	hdptx_write(hdptx, LANE_REG(0300), 0x82);
	hdptx_write(hdptx, SB_REG(010f), 0xc1);
	hdptx_write(hdptx, SB_REG(0110), 0x1);
	hdptx_write(hdptx, LANE_REG(0301), 0x80);
	hdptx_write(hdptx, LANE_REG(0401), 0x80);
	hdptx_write(hdptx, LANE_REG(0501), 0x80);
	hdptx_write(hdptx, LANE_REG(0601), 0x80);

	reset_assert(&hdptx->rsts[RST_LANE]);
	reset_assert(&hdptx->rsts[RST_CMN]);
	reset_assert(&hdptx->rsts[RST_INIT]);

	regmap_write(hdptx->grf, GRF_HDPTX_CON0,
		     (HDPTX_I_PLL_EN | HDPTX_I_BIAS_EN | HDPTX_I_BGR_EN) << 16);
	hdptx->rate = 0;
}

static const struct ropll_config *rk_hdptx_ropll_cfg(unsigned long rate)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(ropll_tmds_cfg); i++)
		if (ropll_tmds_cfg[i].rate == rate)
			return &ropll_tmds_cfg[i];
	return NULL;
}

/* The ROPLL at the TMDS character rate (8 bits per colour) */
static int rk_hdptx_ropll_tmds_cmn_config(struct rk_hdptx_phy *hdptx,
					  unsigned long rate)
{
	const struct ropll_config *cfg = rk_hdptx_ropll_cfg(rate);
	const int bpc = 8;
	int ret;

	if (!cfg) {
		log_err("hdptx%d: no PLL setting for %lu Hz\n", hdptx->phy_id,
			rate);
		return -EINVAL;
	}

	rk_hdptx_pre_power_up(hdptx);

	hdptx_seq(hdptx, rk_hdptx_common_cmn_init_seq);
	hdptx_seq(hdptx, rk_hdptx_tmds_cmn_init_seq);

	hdptx_write(hdptx, CMN_REG(0051), cfg->pms_mdiv);
	hdptx_write(hdptx, CMN_REG(0055), cfg->pms_mdiv_afc);
	hdptx_write(hdptx, CMN_REG(0059),
		    (cfg->pms_pdiv << 4) | cfg->pms_refdiv);
	hdptx_write(hdptx, CMN_REG(005a), cfg->pms_sdiv << 4);

	hdptx_update_bits(hdptx, CMN_REG(005e), ROPLL_SDM_EN_MASK,
			  FIELD_PREP(ROPLL_SDM_EN_MASK, cfg->sdm_en));
	if (!cfg->sdm_en)
		hdptx_update_bits(hdptx, CMN_REG(005e), 0xf, 0);

	hdptx_update_bits(hdptx, CMN_REG(0064), ROPLL_SDM_NUM_SIGN_RBR_MASK,
			  FIELD_PREP(ROPLL_SDM_NUM_SIGN_RBR_MASK,
				     cfg->sdm_num_sign));

	hdptx_write(hdptx, CMN_REG(0060), cfg->sdm_deno);
	hdptx_write(hdptx, CMN_REG(0065), cfg->sdm_num);

	hdptx_update_bits(hdptx, CMN_REG(0069), ROPLL_SDC_N_RBR_MASK,
			  FIELD_PREP(ROPLL_SDC_N_RBR_MASK, cfg->sdc_n));

	hdptx_write(hdptx, CMN_REG(006c), cfg->sdc_num);
	hdptx_write(hdptx, CMN_REG(0070), cfg->sdc_deno);

	hdptx_update_bits(hdptx, CMN_REG(0086), PLL_PCG_POSTDIV_SEL_MASK,
			  FIELD_PREP(PLL_PCG_POSTDIV_SEL_MASK, cfg->pms_sdiv));
	hdptx_update_bits(hdptx, CMN_REG(0086), PLL_PCG_CLK_SEL_MASK,
			  FIELD_PREP(PLL_PCG_CLK_SEL_MASK, (bpc - 8) >> 1));
	hdptx_update_bits(hdptx, CMN_REG(0086), PLL_PCG_CLK_EN_MASK,
			  FIELD_PREP(PLL_PCG_CLK_EN_MASK, 0x1));

	ret = rk_hdptx_post_enable_pll(hdptx);
	if (!ret)
		hdptx->rate = rate;

	return ret;
}

static int rk_hdptx_ropll_tmds_mode_config(struct rk_hdptx_phy *hdptx)
{
	hdptx_seq(hdptx, rk_hdptx_common_sb_init_seq);

	hdptx_write(hdptx, LNTOP_REG(0200), 0x06);

	if (hdptx->rate > HDMI14_MAX_RATE)
		/* For 1/40 bitrate clk */
		hdptx_seq(hdptx, rk_hdptx_tmds_lntop_highbr_seq);
	else
		/* For 1/10 bitrate clk */
		hdptx_seq(hdptx, rk_hdptx_tmds_lntop_lowbr_seq);

	hdptx_write(hdptx, LNTOP_REG(0206), 0x07);
	hdptx_write(hdptx, LNTOP_REG(0207), 0x0f);

	hdptx_seq(hdptx, rk_hdptx_common_lane_init_seq);
	hdptx_seq(hdptx, rk_hdptx_tmds_lane_init_seq);

	return rk_hdptx_post_enable_lane(hdptx);
}

static int rk_hdptx_phy_power_on(struct phy *phy)
{
	struct rk_hdptx_phy *hdptx = dev_get_priv(phy->dev);
	int ret;

	/* the VOP2 sets the rate through the clock, before the encoder */
	if (!hdptx->rate) {
		log_err("hdptx%d: no TMDS rate set\n", hdptx->phy_id);
		return -EINVAL;
	}

	regmap_write(hdptx->grf, GRF_HDPTX_CON0,
		     HDPTX_MODE_SEL << 16 | FIELD_PREP(HDPTX_MODE_SEL, 0x0));

	ret = rk_hdptx_ropll_tmds_mode_config(hdptx);
	if (ret)
		rk_hdptx_phy_disable(hdptx);

	return ret;
}

static int rk_hdptx_phy_power_off(struct phy *phy)
{
	struct rk_hdptx_phy *hdptx = dev_get_priv(phy->dev);
	u32 status;

	if (!regmap_read(hdptx->grf, GRF_HDPTX_STATUS, &status) &&
	    (status & HDPTX_O_PLL_LOCK_DONE || hdptx->rate))
		rk_hdptx_phy_disable(hdptx);

	return 0;
}

static const struct phy_ops rk_hdptx_phy_ops = {
	.power_on = rk_hdptx_phy_power_on,
	.power_off = rk_hdptx_phy_power_off,
};

static int rk_hdptx_phy_probe(struct udevice *dev)
{
	struct rk_hdptx_phy *hdptx = dev_get_priv(dev);
	fdt_addr_t base;
	int i, ret;

	base = dev_read_addr(dev);
	if (base == FDT_ADDR_T_NONE)
		return -EINVAL;
	hdptx->regs = (void __iomem *)base;

	hdptx->phy_id = -ENODEV;
	for (i = 0; i < ARRAY_SIZE(rk3588_hdptx_phy_ids); i++)
		if (base == rk3588_hdptx_phy_ids[i])
			hdptx->phy_id = i;
	if (hdptx->phy_id < 0) {
		dev_err(dev, "not one of the RK3588's HDPTX PHYs\n");
		return -ENODEV;
	}

	hdptx->grf = syscon_regmap_lookup_by_phandle(dev, "rockchip,grf");
	if (IS_ERR(hdptx->grf))
		return PTR_ERR(hdptx->grf);

	for (i = 0; i < RST_MAX; i++) {
		ret = reset_get_by_name(dev, rk_hdptx_reset_names[i],
					&hdptx->rsts[i]);
		if (ret) {
			dev_err(dev, "no %s reset: %d\n",
				rk_hdptx_reset_names[i], ret);
			return ret;
		}
	}

	/* ref and apb */
	ret = clk_get_bulk(dev, &hdptx->clks);
	if (ret) {
		dev_err(dev, "no clocks: %d\n", ret);
		return ret;
	}
	ret = clk_enable_bulk(&hdptx->clks);
	if (ret) {
		dev_err(dev, "clocks not enabled: %d\n", ret);
		clk_release_bulk(&hdptx->clks);
		return ret;
	}

	reset_deassert(&hdptx->rsts[RST_APB]);
	reset_deassert(&hdptx->rsts[RST_CMN]);
	reset_deassert(&hdptx->rsts[RST_INIT]);

	return 0;
}

/* The ROPLL as a clock: hdmiphypll_clk<id>, a child of the PHY */
static ulong rk_hdptx_phy_clk_get_rate(struct clk *clk)
{
	struct rk_hdptx_phy *hdptx = dev_get_priv(dev_get_parent(clk->dev));

	return hdptx->rate;
}

static ulong rk_hdptx_phy_clk_set_rate(struct clk *clk, ulong rate)
{
	struct rk_hdptx_phy *hdptx = dev_get_priv(dev_get_parent(clk->dev));
	int ret;

	if (hdptx->rate == rate)
		return rate;
	ret = rk_hdptx_ropll_tmds_cmn_config(hdptx, rate);
	if (ret)
		return ret;
	return hdptx->rate;
}

static int rk_hdptx_phy_clk_enable(struct clk *clk)
{
	return 0;
}

static const struct clk_ops rk_hdptx_phy_clk_ops = {
	.get_rate = rk_hdptx_phy_clk_get_rate,
	.set_rate = rk_hdptx_phy_clk_set_rate,
	.enable = rk_hdptx_phy_clk_enable,
};

static int rk_hdptx_phy_clk_probe(struct udevice *dev)
{
	/* the parent, the PHY, is probed first: its registers and resets */
	return 0;
}

U_BOOT_DRIVER(rockchip_hdptx_phy_clk) = {
	.name = "rockchip_hdptx_phy_clk",
	.id = UCLASS_CLK,
	.ops = &rk_hdptx_phy_clk_ops,
	.probe = rk_hdptx_phy_clk_probe,
};

static int rk_hdptx_phy_bind(struct udevice *dev)
{
	struct udevice *clk_dev;
	fdt_addr_t base = dev_read_addr(dev);
	const char *name = base == rk3588_hdptx_phy_ids[1] ?
			   "hdmiphypll_clk1" : "hdmiphypll_clk0";

	/* the VOP2's clocks = <... &hdptxphy0> find it by the PHY's node */
	return device_bind_driver_to_node(dev, "rockchip_hdptx_phy_clk", name,
					  dev_ofnode(dev), &clk_dev);
}

static int rk_hdptx_phy_remove(struct udevice *dev)
{
	struct rk_hdptx_phy *hdptx = dev_get_priv(dev);

	if (hdptx->rate)
		rk_hdptx_phy_disable(hdptx);
	clk_release_bulk(&hdptx->clks);
	return 0;
}

static const struct udevice_id rk_hdptx_phy_ids[] = {
	{ .compatible = "rockchip,rk3588-hdptx-phy" },
	{ }
};

U_BOOT_DRIVER(rockchip_hdptx_phy) = {
	.name = "rockchip_hdptx_phy",
	.id = UCLASS_PHY,
	.of_match = rk_hdptx_phy_ids,
	.ops = &rk_hdptx_phy_ops,
	.bind = rk_hdptx_phy_bind,
	.probe = rk_hdptx_phy_probe,
	.remove = rk_hdptx_phy_remove,
	.priv_auto = sizeof(struct rk_hdptx_phy),
	.flags = CONFIG_IS_ENABLED(VIDEO_REMOVE) ? DM_FLAG_OS_PREPARE : 0,
};

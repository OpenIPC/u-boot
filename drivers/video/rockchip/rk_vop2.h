/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2017 Theobroma Systems Design und Consulting GmbH
 */

#ifndef __RK_VOP2_H__
#define __RK_VOP2_H__

#include <asm/arch-rockchip/vop_rk3568.h>

struct clk;
struct display_timing;
struct regmap;

struct rk_vop2_priv {
	void *grf;
	void *regs;
	int vp;
	int layer;
	/* the endpoint's reg: ROCKCHIP_VOP2_EP_* (rockchip,vop2.h) */
	int ep_id;
	/* RK3588: the VOP and VO1 GRFs */
	struct regmap *vop_grf;
	struct regmap *vo1_grf;
	/* RK3588: the port's dclk runs from the HDMI PHY's PLL */
	bool dclk_from_phy;
};

enum vop2_features {
	VOP_FEATURE_OUTPUT_10BIT = (1 << 0),
};

enum vop2_layer {
	ROCKCHIP_VOP2_CLUSTER0 = 0,
	ROCKCHIP_VOP2_CLUSTER1,
	ROCKCHIP_VOP2_CLUSTER2,
	ROCKCHIP_VOP2_CLUSTER3,
	ROCKCHIP_VOP2_ESMART0,
	ROCKCHIP_VOP2_ESMART1,
	ROCKCHIP_VOP2_ESMART2,
	ROCKCHIP_VOP2_ESMART3,
	ROCKCHIP_VOP2_SMART0 = 6,
	ROCKCHIP_VOP2_SMART1,
	ROCKCHIP_VOP2_RESERVED = -1,
};

struct rkvop2_platdata {
	const u8 delay;
	const s8 bg_dly[4]; /* VOP2 supports up to 4 video ports (0-3) */
	const s8 vp_lyr[4];
	const s8 layers[8];
};

struct rkvop2_driverdata {
	/* configuration */
	u32 features;
	void (*platdata);
	/* block-specific setters/getters */
	void (*enable_output)(struct udevice *dev, enum vop_modes mode, u32 port);
	void (*set_pin_polarity)(struct udevice *dev, enum vop_modes mode, u32 port);
	/* the video port's pixel clock; without it, clk_set_rate(dclk) */
	int (*set_dclk)(struct udevice *dev, struct clk *dclk, int port,
			ulong rate);
	/* the port's window off, the clocks back: undoes a failed start */
	void (*disable)(struct udevice *dev);
};


/**
 * rk_vop2_probe() - common probe implementation
 *
 * Performs the rk_display_init on each port-subnode until finding a
 * working port (or returning an error if none of the ports could be
 * successfully initialised).
 *
 * @dev:	device
 * Return: 0 if OK, -ve if something went wrong
 */
int rk_vop2_probe(struct udevice *dev);

/**
 * rk_vop2_bind() - common bind implementation
 *
 * Sets the plat->size field to the amount of memory to be reserved for
 * the framebuffer: this is always
 *     (32 BPP) x VIDEO_ROCKCHIP_MAX_XRES x VIDEO_ROCKCHIP_MAX_YRES
 *
 * @dev:	device
 * Return: 0 (always OK)
 */
int rk_vop2_bind(struct udevice *dev);

#endif

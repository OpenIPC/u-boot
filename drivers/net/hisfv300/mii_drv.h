/*
 * Copyright (c) Hisilicon Technologies Co., Ltd. 2018-2020. All rights reserved.
 * Description: hieth mii operation
 * Author: KTP_BSP
 * Create: 2018-10-08
 * Notes:
 */

#ifndef __HIETH_MII_DRV_H__
#define __HIETH_MII_DRV_H__

#define PHY_ID_KSZ8051 0x00221550
#define PHY_ID_KSZ8081 0x00221560
#define PHY_ID_MASK    0xFFFFFFF0

bool phy_detected(const char *devname, unsigned char phyaddr,
		  enum if_mode phy_intf);
#endif
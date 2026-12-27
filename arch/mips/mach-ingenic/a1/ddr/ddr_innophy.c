/*
 * DDR driver for Synopsys DWC DDR PHY.
 * Used by Jz4775, JZ4780...
 *
 * Copyright (C) 2013 Ingenic Semiconductor Co.,Ltd
 * Author: Zoro <ykli@ingenic.cn>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2 of
 * the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston,
 * MA 02111-1307 USA
 */

#include <config.h>
#include <common.h>
#include <hang.h>
#include <linux/delay.h>
#include <mach/ingenic.h>
#include <a1_ddr.h>
#include <linux/string.h>
#include <malloc.h>
#include <ddr/ddr_common.h>
#include <asm/cacheops.h>
#include <asm/dma-default.h>

#include <asm/io.h>
#include <asm/arch/clk.h>
#include "ddr_debug.h"

#define ddr_hang() do{						\
		printf("%s %d\n",__FUNCTION__,__LINE__);	\
		hang();						\
	}while(0)

/*#define DEBUG*/
/*#define DEBUG_READ_WRITE */
//#define CONFIG_DDR_DEBUG 1
//#define DDR_EFUSE_DEBUG

DECLARE_GLOBAL_DATA_PTR;

int ddr_param_efuse_init(ddr3_param_t *ddr3_param_data, bool is16bitdw);

ddr3_param_t a1n_ddr3_param = {
    .version = "A1N@V20230825a",
    .params = {
        [odt_pd] = 1,
        [odt_pu] = 0,
        [drvcmd_pd] = 0xe,
        [drvcmd_pu] = 0xe,
        [drvcmdck_pd] = 0xe,
        [drvcmdck_pu] = 0xe,
        [drvalah_pd] = 0x14,
        [drvalah_pu] = 0x14,
        [drvblbh_pd] = 0x14,
        [drvblbh_pu] = 0x14,
        [dqA] = 0x10,
        [dqB] = 7,
        [vref] = 0x80,
        [kgd_odt] = 1,//001
        [kgd_ds] = 1,//01
        [dqsA] = 0x20,
        [dqsB] = 0x20
    }
};

ddr3_param_t a1x_ddr3_param= {
    .version = "A1X@V20230825a",
    .params = {
        [odt_pd] = 5,
        [odt_pu] = 11,
        [drvcmd_pd] = 0x1e,
        [drvcmd_pu] = 0x1e,
        [drvcmdck_pd] = 0x1e,
        [drvcmdck_pu] = 0x1e,
        [drvalah_pd] = 0xf,
        [drvalah_pu] = 0xf,
        [drvblbh_pd] = 0xf,
        [drvblbh_pu] = 0xf,
        [dqA] = 0xf,
        [dqB] = 0xd,
        [vref] = 0xa0,//160
        [kgd_odt] = 2,
        [kgd_ds] = 0,
        [dqsA] = 0x21,
        [dqsB] = 0x21
    }
};

ddr3_param_t a1a_ddr3_param = {
    .version = "A1A@V20230825a",
    .params = {
        [odt_pd] = 7,
        [odt_pu] = 12,
        [drvcmd_pd] = 0xe,
        [drvcmd_pu] = 0xe,
        [drvcmdck_pd] = 0xe,
        [drvcmdck_pu] = 0xe,
        [drvalah_pd] = 0x14,
        [drvalah_pu] = 0x14,
        [drvblbh_pd] = 0x14,
        [drvblbh_pu] = 0x14,
        [dqA] = 0x14,
        [dqB] = 0x14,
        [vref] = 0x96,//150
        [kgd_odt] = 1,
        [kgd_ds] = 1,
        [dqsA] = 0x23,
        [dqsB] = 0x23
    }
};

ddr3_param_t a1nt_ddr3_param = {
    .version = "A1NT@V20230825a",
    .params = {
        [odt_pd] = 3,
        [odt_pu] = 1,
        [drvcmd_pd] = 0xe,
        [drvcmd_pu] = 0xe,
        [drvcmdck_pd] = 0xe,
        [drvcmdck_pu] = 0xe,
        [drvalah_pd] = 0x14,
        [drvalah_pu] = 0x14,
        [drvblbh_pd] = 0x14,
        [drvblbh_pu] = 0x14,
        [dqA] = 0x10,
        [dqB] = 0xf,
        [vref] = 0x80,
        [kgd_odt] = 2,
        [kgd_ds] = 1,
        [dqsA] = 0x20,
        [dqsB] = 0x21
    }
};

ddr3_param_t a1l_ddr3_param = {
    .version = "A1L@V20230825a",
    .params = {
        [odt_pd] = 1,
        [odt_pu] = 1,
        [drvcmd_pd] = 0xe,
        [drvcmd_pu] = 0xe,
        [drvcmdck_pd] = 0xe,
        [drvcmdck_pu] = 0xe,
        [drvalah_pd] = 0x14,
        [drvalah_pu] = 0x14,
        [drvblbh_pd] = 0x14,
        [drvblbh_pu] = 0x14,
        [dqA] = 0xe,
        [dqB] = 0xe,
        [vref] = 0x80,
        [kgd_odt] = 1,
        [kgd_ds] = 1,
        [dqsA] = 0x1c,
        [dqsB] = 0x1c
    }
};

#define FUNC_ENTER()
#define FUNC_EXIT()
#define dump_ddrc_register()
#define dump_ddrp_register()
#define dump_ddrp_driver_strength_register()

#define dump_ddrp_per_bit_de_skew()

/*
        设置DQ
        dqnum等于-1是设置整组。

        abchannel ： 0 a通道  1 b通道
        dqnum DQ编号
        bitoffset 比对的位偏移
*/
static void ddr_test_phy_dq_bit_set(int abchannel,int dqnum,int val)
{
        int dqx;
	unsigned int reg_offset[2] = {0x1c0, 0x220}; //AB通道
	int DQxRxOFFSET[]={0x2,0x4,0x6,0x8,0xa,0xc,0xe,0x10,0x17,0x19,0x1b,0x1d,0x1f,0x21,0x23,0x25};
        int chl=reg_offset[abchannel];

        if(dqnum == -1)
        {
                 for(dqx=0;dqx <= 15;dqx++)
                 {
                         writel(val,  DDR_PHY_BASE+(chl+DQxRxOFFSET[dqx])*4);
                 }
        }
        else
        {
                writel(val,  DDR_PHY_BASE+(chl+DQxRxOFFSET[dqnum])*4);
        }
}

static void mem_remap(void)
{
	int i;
			unsigned int remap_array[5];
			memcpy(remap_array, pddr_params->array, sizeof(remap_array));
		for(i = 0;i < ARRAY_SIZE(remap_array);i++)
		{
			printf("remap_array[%d] is 0x%x\n", i, remap_array[i]);
			ddr_writel(remap_array[i],DDRC_REMAP(i+1));
		}
}

//#define ddr_writel(value, reg)	writel((value), DDRC_BASE + reg)

static void ddrp_reg_set_range(u32 offset, u32 startbit, u32 bitscnt, u32 value)
{
	u32 reg = 0;
	u32 mask = 0;
	mask = ((0xffffffff>>startbit)<<(startbit))&((0xffffffff<<(32-startbit-bitscnt))>>(32-startbit-bitscnt));
	reg = readl(DDRC_BASE+DDR_PHY_OFFSET+(offset*4));
	reg = (reg&(~mask))|((value<<startbit)&mask);
	//printf("value = %x, reg = %x, mask = %x", value, reg, mask);
	writel(reg, DDRC_BASE+DDR_PHY_OFFSET+(offset*4));
}

static void ddr_param_write(ddr3_param_t *ddr3_param)
{
    if(ddr3_param)
    {
        //odt
        //pull down
        writel(ddr3_param->params[odt_pd], DDR_PHY_BASE+4*0x140);
        writel(ddr3_param->params[odt_pd], DDR_PHY_BASE+4*0x150);
        writel(ddr3_param->params[odt_pd], DDR_PHY_BASE+4*0x160);
        writel(ddr3_param->params[odt_pd], DDR_PHY_BASE+4*0x170);

        //pull up
        writel(ddr3_param->params[odt_pu], DDR_PHY_BASE+4*0x141);
        writel(ddr3_param->params[odt_pu], DDR_PHY_BASE+4*0x151);
        writel(ddr3_param->params[odt_pu], DDR_PHY_BASE+4*0x161);
        writel(ddr3_param->params[odt_pu], DDR_PHY_BASE+4*0x171);

        //driver cmd
        writel(ddr3_param->params[drvcmd_pd], DDR_PHY_BASE+4*0x130);
        writel(ddr3_param->params[drvcmd_pu], DDR_PHY_BASE+4*0x131);

        //driver cmd ck
        writel(ddr3_param->params[drvcmdck_pd], DDR_PHY_BASE+4*0x132);
        writel(ddr3_param->params[drvcmdck_pu], DDR_PHY_BASE+4*0x133);

        //driver dq
        writel(ddr3_param->params[drvalah_pd], DDR_PHY_BASE+4*0x142);
        writel(ddr3_param->params[drvalah_pu], DDR_PHY_BASE+4*0x143);
        writel(ddr3_param->params[drvalah_pd], DDR_PHY_BASE+4*0x152);
        writel(ddr3_param->params[drvalah_pu], DDR_PHY_BASE+4*0x153);

        writel(ddr3_param->params[drvblbh_pd], DDR_PHY_BASE+4*0x162);
        writel(ddr3_param->params[drvblbh_pu], DDR_PHY_BASE+4*0x163);
        writel(ddr3_param->params[drvblbh_pd], DDR_PHY_BASE+4*0x172);
        writel(ddr3_param->params[drvblbh_pu], DDR_PHY_BASE+4*0x173);

        //set AB chl dqs
        writel(ddr3_param->params[dqsA], DDR_PHY_BASE+((0x1c0 + 0x12)*4));
        writel(ddr3_param->params[dqsA], DDR_PHY_BASE+((0x1c0 + 0x27)*4));
        writel(ddr3_param->params[dqsA], DDR_PHY_BASE+((0x1c0 + 0x2a)*4));
        writel(ddr3_param->params[dqsA], DDR_PHY_BASE+((0x1c0 + 0x2b)*4));

        writel(ddr3_param->params[dqsB], DDR_PHY_BASE+((0x220 + 0x12)*4));
        writel(ddr3_param->params[dqsB], DDR_PHY_BASE+((0x220 + 0x27)*4));
        writel(ddr3_param->params[dqsB], DDR_PHY_BASE+((0x220 + 0x2a)*4));
        writel(ddr3_param->params[dqsB], DDR_PHY_BASE+((0x220 + 0x2b)*4));

        ddr_test_phy_dq_bit_set(0, -1, ddr3_param->params[dqA]); //set a channel dq value
        ddr_test_phy_dq_bit_set(1, -1, ddr3_param->params[dqB]); //set b channel dq value

        //setvref
        //A_L
        ddrp_reg_set_range(0x140+0x07, 0, 8, ddr3_param->params[vref]);
        //A_H
        ddrp_reg_set_range(0x140+0x17, 0, 8, ddr3_param->params[vref]);
        //B_L
        ddrp_reg_set_range(0x160+0x07, 0, 8, ddr3_param->params[vref]);
        //B_H
        ddrp_reg_set_range(0x160+0x17, 0, 8, ddr3_param->params[vref]);

    }
}

static void ddrc_post_init(void)
{
	ddr_writel(pddr_params->DDRC_REFCNT_VALUE, DDRC_REFCNT);
	mem_remap();
	ddr_writel(pddr_params->DDRC_CTRL_VALUE, DDRC_CTRL);

	ddr_writel(pddr_params->DDRC_CGUC0_VALUE, DDRC_CGUC0);
	ddr_writel(pddr_params->DDRC_CGUC1_VALUE, DDRC_CGUC1);
}

static void ddrc_prev_init(void)
{
	FUNC_ENTER();

	/* DDRC CFG init*/
	/* /\* DDRC CFG init*\/ */
	/* ddr_writel(DDRC_CFG_VALUE, DDRC_CFG); */
	/* DDRC timing init*/
	ddr_writel(pddr_params->DDRC_TIMING1_VALUE, DDRC_TIMING(1));
	ddr_writel(pddr_params->DDRC_TIMING2_VALUE, DDRC_TIMING(2));
	ddr_writel(pddr_params->DDRC_TIMING3_VALUE, DDRC_TIMING(3));
	ddr_writel(pddr_params->DDRC_TIMING4_VALUE, DDRC_TIMING(4));
	ddr_writel(pddr_params->DDRC_TIMING5_VALUE, DDRC_TIMING(5));

	/* DDRC memory map configure*/
	ddr_writel(pddr_params->DDRC_MMAP0_VALUE, DDRC_MMAP0);
	ddr_writel(pddr_params->DDRC_MMAP1_VALUE, DDRC_MMAP1);

	/* ddr_writel(DDRC_CTRL_CKE, DDRC_CTRL); */
	ddr_writel((pddr_params->DDRC_CTRL_VALUE) & ~(7 << 12), DDRC_CTRL);
	FUNC_EXIT();
}

static enum ddr_type get_ddr_type(void)
{
	int type;
	ddrc_cfg_t ddrc_cfg;
	ddrc_cfg.d32 = pddr_params->DDRC_CFG_VALUE;
	switch(ddrc_cfg.b.TYPE){
	case 3:
		type = LPDDR;
		break;
	case 4:
		type = DDR2;
		break;
	case 5:
		type = LPDDR2;
		break;
	case 6:
		type = DDR3;
		break;
	default:
		type = UNKOWN;
		debug("unsupport ddr type!\n");
		ddr_hang();
	}
	return type;
}

static void ddrc_reset_phy(void)
{
	FUNC_ENTER();
	ddr_writel(0xf << 20, DDRC_CTRL);
	mdelay(1);
	ddr_writel(0x8 << 20, DDRC_CTRL);  //dfi_reset_n low for innophy
	mdelay(1);
	FUNC_EXIT();
}

static void ddrp_pll_init(unsigned int rate)
{
	unsigned int val;
	unsigned int timeout = 1000000;

	/* fbdiv={reg21[0],reg20[7:0]};
	 * pre_div = reg22[4:0];
	 * post_div = 2^reg22[7:5];
	 * fpll_4xclk = fpll_refclk * fbdiv / ( post_div * pre_div);
	 *			  = fpll_refclk * 16 / ( 1 * 4 ) = fpll_refclk * 4;
	 * fpll_1xclk = fpll_2xclk / 2 = fpll_refclk;
	 * Use: IN:fpll_refclk, OUT:fpll_4xclk */

	/* reg20; bit[7:0]fbdiv M[7:0] */

	val = ddr_readl(DDRP_INNOPHY_MEM_CFG);
	val &= ~(0xff);
	val |= 0xa;
	ddr_writel(val, DDRP_INNOPHY_MEM_CFG);

	/* reg1f; bit[7:4]reserved; bit[3:0]DQ width
	 * DQ width bit[3:0]:0x1:8bit,0x3:16bit,0x7:24bit,0xf:32bit */
	val = ddr_readl(DDRP_INNOPHY_DQ_WIDTH);
	val &= ~(0xf);
	if (pddr_params->config_ddr_dw32 == 1)
		val |= 0xf; /*0x0f:32bit*/
	else
		val |= DDRP_DQ_WIDTH_DQ_H | DDRP_DQ_WIDTH_DQ_L; /* 0x3:16bit */

	ddr_writel(val, DDRP_INNOPHY_DQ_WIDTH);

	/* bit[3]reset digital core; bit[2]reset analog logic; bit[0]Reset Initial status
	 * other reserved */
	val = ddr_readl(DDRP_INNOPHY_INNO_PHY_RST);
	val &= ~(0xff);
	val |= 0x0d;
	ddr_writel(val, DDRP_INNOPHY_INNO_PHY_RST);

	/* CWL */
	val = ddr_readl(DDRP_INNOPHY_CWL);
	val &= ~(0xf);
	val |= pddr_params->DDRP_CWL_VALUE;
	ddr_writel(val, DDRP_INNOPHY_CWL);

	/* CL */
	val = ddr_readl(DDRP_INNOPHY_CL);
	val &= ~(0xf);
	val |= pddr_params->DDRP_CL_VALUE;
	ddr_writel(val, DDRP_INNOPHY_CL);

	/* AL */
	val = ddr_readl(DDRP_INNOPHY_AL);
	val &= ~(0xf);
	val = 0x0;
	ddr_writel(val, DDRP_INNOPHY_AL);

       val = ddr_readl(DDRP_INNOPHY_PLL_PD);
       val &= ~(0xff);
       val |= 0x0;
       ddr_writel(val, DDRP_INNOPHY_PLL_PD);

       /*Edwin.wen@20230206 A1 inno phy pll set with different rate */
        if(rate > 162500000 && (rate <= 325000000))
        {
                val = ddr_readl(DDRP_INNOPHY_PLL_CTRL);
                val = val | (0x1 << 7);
                ddr_writel(val, DDRP_INNOPHY_PLL_CTRL);

                val = ddr_readl(DDRP_INNOPHY_PLL_PD);
                val = val |( 0x2 << 5);
                ddr_writel(val, DDRP_INNOPHY_PLL_PD);

        }else if((rate > 325000000) && (rate <= 650000000 ))
        {
                val = ddr_readl(DDRP_INNOPHY_PLL_CTRL);
                val = val | (0x1 << 7);
                ddr_writel(val, DDRP_INNOPHY_PLL_CTRL);

                val = ddr_readl(DDRP_INNOPHY_PLL_PD);
                val = val |( 0x1 << 5);
                ddr_writel(val, DDRP_INNOPHY_PLL_PD);
        }else
        {}//650Mhz-900Mhz default 0.

	while(!(ddr_readl(DDRP_INNOPHY_PLL_LOCK) & 1 << 2) && --timeout);
	if(!timeout) {
		printf("DDRP_INNOPHY_PLL_LOCK time out!!!\n");
		hang();
	}
	//mdelay(20);
    //dump_ddrp_driver_strength_register();
}

static void ddrp_write_leveling_calibration(void)
{
	ddrp_writel_byidx((pddr_params->DDR_MR1_VALUE)&0xff, DDRP_REG_OFFSET_WR_LEVEL1);
	ddrp_writel_byidx((1<<6)|(((pddr_params->DDR_MR1_VALUE)>>8)&0x3f), DDRP_REG_OFFSET_WR_LEVEL2);
}

static void ddrp_hardware_calibration(void)
{
	unsigned int val;
	unsigned int timeout = 1000000;

	if (a1_chip_type() == A1_CHIP_A1A)
		ddrp_write_leveling_calibration();
	ddr_writel(0, DDRP_INNOPHY_TRAINING_CTRL);
	ddr_readl(DDRP_INNOPHY_TRAINING_CTRL);
	debug("ddr training into!\n");
	ddr_writel(1, DDRP_INNOPHY_TRAINING_CTRL);
	if (pddr_params->config_ddr_dw32 == 1) {
			do
			{
				val = ddr_readl(DDRP_INNOPHY_CALIB_DONE);
			} while (((val & 0xf) != 0xf) && --timeout);/*32bit ddr mode*/
	} else {
			do
			{
				val = ddr_readl(DDRP_INNOPHY_CALIB_DONE);
			} while (((val & 0xf) != 0x3) && --timeout);/*16bit ddr mode*/
			printf("timeout is %d, val = 0x%x\n", timeout, val);
	}

	if(!timeout) {
		printf("timeout:INNOPHY_CALIB_DONE %x\n", ddr_readl(DDRP_INNOPHY_CALIB_DONE));
		hang();
	}

	ddr_writel(ddr_readl(DDRP_INNOPHY_TRAINING_CTRL)&(~0x1), DDRP_INNOPHY_TRAINING_CTRL);
	{
		int reg1, reg2;
		printf("ddrp rx hard calibration:\n");
		reg1 = ddr_readl(DDRP_INNOPHY_CALIB_DELAY_AL_RESULT1);
		printf("ddrp rx hard calibration: reg1 is 0x%x\n",reg1);
		reg2 = ddr_readl(DDRP_INNOPHY_CALIB_DELAY_AL_RESULT2);
		printf("ddrp rx hard calibration:reg2 is 0x%x\n", reg2);
		printf("CALIB_AL: cyc %d, oph %d, dll %d\n", reg1, reg2&0x3, reg2>>3&0x1f);
		reg1 = ddr_readl(DDRP_INNOPHY_CALIB_DELAY_AH_RESULT1);
		reg2 = ddr_readl(DDRP_INNOPHY_CALIB_DELAY_AH_RESULT2);
		printf("CALIB_AH: cyc %d, oph %d, dll %d\n", reg1, reg2&0x3, reg2>>3&0x1f);
		reg1 = ddr_readl(DDRP_INNOPHY_CALIB_DELAY_BL_RESULT1);
		reg2 = ddr_readl(DDRP_INNOPHY_CALIB_DELAY_BL_RESULT2);
		printf("CALIB_BL: cyc %d, oph %d, dll %d\n", reg1, reg2&0x3, reg2>>3&0x1f);
		reg1 = ddr_readl(DDRP_INNOPHY_CALIB_DELAY_BH_RESULT1);
		reg2 = ddr_readl(DDRP_INNOPHY_CALIB_DELAY_BH_RESULT2);
		printf("CALIB_BH: cyc %d, oph %d, dll %d\n", reg1, reg2&0x3, reg2>>3&0x1f);
	}
}

static void ddr_phy_init(unsigned int rate)
{
	u32 idx;
	u32  val;
	ddrp_pll_init(rate);
}
/*
 * Name     : ddrp_calibration_manual()
 * Function : control the RX DQS window delay to the DQS
 *
 * a_low_8bit_delay	= al8_2x * clk_2x + al8_1x * clk_1x;
 * a_high_8bit_delay	= ah8_2x * clk_2x + ah8_1x * clk_1x;
 *
 * */
static void ddrc_dfi_init(enum ddr_type type, int bypass,unsigned short chip,ddr3_param_t *ddr3_param)
{
    int thirdword = 0;
    int reg_value = 0;

    FUNC_ENTER();

                if(pddr_params->config_ddr_dw32 == 1) {
                        ddr_writel((DDRC_DWCFG_DFI_INIT_START | 1), DDRC_DWCFG); // dfi_init_start high 0x09
                        ddr_writel(1, DDRC_DWCFG); // set buswidth 32bit
                } else {
                        ddr_writel((DDRC_DWCFG_DFI_INIT_START), DDRC_DWCFG); // dfi_init_start high ddr buswidth 16bit
                        ddr_writel(0, DDRC_DWCFG); // set buswidth 16bit
                }
                while(!(ddr_readl(DDRC_DWSTATUS) & DDRC_DWSTATUS_DFI_INIT_COMP)); //polling dfi_init_complete

                udelay(50);
                ddr_writel(0, DDRC_CTRL); //set dfi_reset_n high
                ddr_writel(pddr_params->DDRC_CFG_VALUE, DDRC_CFG);
                udelay(500);
                ddr_writel(DDRC_CTRL_CKE, DDRC_CTRL); // set CKE to high
                udelay(10);

                switch(type) {
                        case DDR2:
                                break;
                        case LPDDR2:
                        break;
                case DDR3:
#define DDRC_LMR_MR(n)															\
                        (pddr_params->DDRC_DLMR_VALUE) | DDRC_LMR_START | DDRC_LMR_CMD_LMR |            \
                        ((pddr_params->DDR_MR##n##_VALUE & 0xffff) << DDRC_LMR_DDR_ADDR_BIT) |  \
                                (((pddr_params->DDR_MR##n##_VALUE >> 16) & 0x7) << DDRC_LMR_BA_BIT)
                        ddr_writel(0, DDRC_LMR);udelay(5);
                        ddr_writel(DDRC_LMR_MR(2), DDRC_LMR); //MR2
                        printf("mr2: %x\n", DDRC_LMR_MR(2));
                        udelay(5);
                        ddr_writel(0, DDRC_LMR);udelay(5);
                        ddr_writel(DDRC_LMR_MR(3), DDRC_LMR); //MR3
                        printf("mr3: %x\n", DDRC_LMR_MR(3));
                        udelay(5);
                        //取出MR1 A9 A6 A2,A5 A1
                        reg_value = (pddr_params->DDR_MR1_VALUE & 0xFFFFFD99) | (((ddr3_param->params[kgd_odt] >> 2) & 0x1)<< 9)\
                        | (((ddr3_param->params[kgd_odt] >> 1) & 0x1)<< 6) | ((ddr3_param->params[kgd_odt] & 0x1)<< 2)\
                        | (((ddr3_param->params[kgd_ds] >> 1) & 0x1)<< 5) | ((ddr3_param->params[kgd_ds] & 0x1)<< 1);

                        reg_value = pddr_params->DDRC_DLMR_VALUE | DDRC_LMR_START | DDRC_LMR_CMD_LMR | \
                        ((reg_value & 0xffff) << DDRC_LMR_DDR_ADDR_BIT) |       \
                        (((reg_value >> 16) & 0x7) << DDRC_LMR_BA_BIT);

                        ddr_writel(0, DDRC_LMR);udelay(5);
                        ddr_writel(reg_value, DDRC_LMR); //MR1
                        printf("mr1: %x\n", reg_value);
                        udelay(5);

                        ddr_writel(0, DDRC_LMR);udelay(5);
                        ddr_writel(DDRC_LMR_MR(0), DDRC_LMR); //MR0
                        printf("mr0: %x\n", DDRC_LMR_MR(0));
                        udelay(5);

                        switch (chip)
                        {
                                case 0x1111://A1N
                                case 0x5555://A1NT
                                case 0x3333://A1L
                                case 0x4444://A1A
                                case 0x2222://A1X
                                        ddr_writel((pddr_params->DDRC_DLMR_VALUE) | DDRC_LMR_START | DDRC_LMR_CMD_ZQCL_CS0, DDRC_LMR); //ZQCL
                                        printf("ZQCL ENABLE\n");
                                        break;
                                default:
                                        ddr_hang();
                                        break;
                        }

                        udelay(5);

#undef DDRC_LMR_MR

                        break;
                default:
                        ddr_hang();
                }

    FUNC_EXIT();
}

struct ddr_calib_value {
	unsigned int rate;
	unsigned int refcnt;
	unsigned char bypass_al;
	unsigned char bypass_ah;
};

#define REG32(addr) *(volatile unsigned int *)(addr)
#define CPM_DDRCDR (0xb000002c)

int ddrp_set_rfifo()
{
	ddrp_reg_set_range(0x1, 5, 1, 1);
	ddrp_reg_set_range(0xe, 0, 3, 3);
	return 0;
}

/* DDR sdram init */
/* The display's port, 3, before the others, or it runs dry */
static void ddrc_port_priority(void)
{
	int i;

	for (i = 1; i <= 8; i++)
		ddr_writel(ddr_readl(DDRC_CCHC(i)) | (i == 3 ? 0xf : 0x2),
			   DDRC_CCHC(i));
}

void sdram_init(void)
{
	enum ddr_type type;
	unsigned int rate;
	int bypass = 0;
    unsigned short chipid = 0;
    ddr3_param_t *ddr3_param_ptr = NULL;
    bool is16dw = false;

	type = get_ddr_type();
	debug("ddr type is =%d\n",type);

	chipid = a1_chip_type();
        printf("chipid 0x%x\n",chipid);

    switch (chipid)
    {
        case 0x1111://A1N
            ddr3_param_ptr = &a1n_ddr3_param;
            is16dw = true;
            break;
        case 0x2222://A1X
            ddr3_param_ptr = &a1x_ddr3_param;
            break;
        case 0x3333://A1L
            ddr3_param_ptr = &a1l_ddr3_param;
            is16dw = true;
            break;
        case 0x4444://A1A
            ddr3_param_ptr = &a1a_ddr3_param;
            break;
        case 0x5555://A1NT
            ddr3_param_ptr = &a1nt_ddr3_param;
            break;
        default:
            printf("chipid error,no ddr param!\n\n");
            hang();
    }

    printf("%s\n",ddr3_param_ptr->version);
    ddr_param_efuse_init(ddr3_param_ptr, is16dw);

	clk_set_rate(DDR, gd->arch.gi->ddrfreq);
	/*if(ddr_hook && ddr_hook->prev_ddr_init)*/
		/*ddr_hook->prev_ddr_init(type);*/
	rate = clk_get_rate(DDR);

    printf("DDR clk rate: %d\n\n", rate);

	ddrc_reset_phy();
	//mdelay(20);
	ddr_phy_init(rate);

    ddr_param_write(ddr3_param_ptr);

    ddrc_dfi_init(type, bypass, chipid ,ddr3_param_ptr);
	ddrc_prev_init();

	ddrp_hardware_calibration();

	ddrc_post_init();

	/*get_dynamic_calib_value(rate);*/
	if(pddr_params->DDRC_AUTOSR_EN_VALUE) {
		ddr_writel(pddr_params->DDRC_AUTOSR_CNT_VALUE, DDRC_AUTOSR_CNT);
		ddr_writel(1, DDRC_AUTOSR_EN);
	} else {
		ddr_writel(pddr_params->DDRC_AUTOSR_CNT_VALUE, DDRC_AUTOSR_CNT);
		ddr_writel(0, DDRC_AUTOSR_EN);
	}

	ddrc_port_priority();
	ddr_writel(pddr_params->DDRC_HREGPRO_VALUE, DDRC_HREGPRO);
	ddr_writel(pddr_params->DDRC_PREGPRO_VALUE, DDRC_PREGPRO);
	//ddrp_set_rx_vref();
	ddrp_set_rfifo();

	//ddrp_try_per_bit_de_skew();
	//ddrp_set_per_bit_de_skew();
	//dump_ddrp_per_bit_de_skew();
	debug("sdram init finished\n");
}


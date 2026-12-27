/*
 * DDR driver for A1 .
 * Used by A1 ddr param set.
 *
 * Copyright (C) 2023 Ingenic Semiconductor Co.,Ltd
 * Author: Edwin <cwen@ingenic.cn>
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

/*#define DEBUG*/
/*#define DEBUG_READ_WRITE */
//#define CONFIG_DDR_DEBUG 1

#include <config.h>
#include <common.h>
#include <hang.h>
#include <mach/ingenic.h>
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

#define A1_EFUSE_PARAM_REG0 0xb3540244
#define A1_EFUSE_PARAM_REG1 0xb3540248

#define A1_EFUSE_PARAM_HAMM_NUBBIT_16BIT 52
#define A1_EFUSE_PARAM_DATA_NUBBIT_16BIT 44
#define A1_EFUSE_PARAM_INDEX_MODE_BIT 1
#define A1_EFUSE_PARAM_LAST_XOR_BIT 1

#define A1_EFUSE_PARAM_HAMM_NUBBIT_32BIT 64
#define A1_EFUSE_PARAM_DATA_NUBBIT_32BIT 56

#define A1_EFUSE_INDEX_MODE_WIDTH 4

const int A1_DDR_ODT_REMAP[16] = {0,1,2,3,4,5,6,7,8,9,0xA,0xB, 0xD,0x18,0x1B,0x1F};

const int A1_DDR_DRVCMD_REMAP[16] = {0,1,2,3,4,5,6,7,8,9,0xA,0xB, 0xE,0x18,0x1B,0x1F};
const int A1_DDR_DRVDATA_REMAP[16] = {0,1,2,3,4,5,6,7,8,9,0xA,0xB, 0x14,0x18,0x1B,0x1F};

const int A1_DDR_DQ_REMAP[16] = { 5,7,9,11,13,14,15,16,17,18,19,20,21,22,24,26};
const int A1_DDR_VREF_REMAP[8] = {118,128,138,148,158,168,178,188};

const unsigned char A1_DDR_PARAM_WIDTH[kgd_ds+1] = {
    5,//odt_pd
    5,//odt_pu
    5,//drvcmd_pd
    5,//drvcmd_pu
    5,//drvcmdck_pd
    5,//drvcmdck_pu
    5,//drvalah_pd
    5,//drvalah_pu
    5,//drvblbh_pd
    5,//drvblbh_pu
    6,//dqA
    6,//dqB
    8,//vref
    3,//kgd_odt
    2 //kgd_ds
    };

int check_ParityBits(int dataBits) {
    int m = 1;
    while ((1 << m) < (dataBits + m + 1)) {
        m++;
    }
    return m;
}

void get_index_ddr(int index, int data,ddr3_param_t *ddr_data)
{

    if(index < odt_pd || index > kgd_ds){
        printf("index not support!\n");
        return;
    }else{
        ddr_data->params[index] = data;
        printf("get ddr3_data.index%d is 0x%x\n",index, data);
    }
}

int get_param_width(int index)
{
    int width = -1;

    if(index < odt_pd || index > kgd_ds){
        printf("param not support!\n");
        return -1;
    }

    width = A1_DDR_PARAM_WIDTH[index];

    return width;
}

void get_ddr_data(int data[], int numBits ,ddr3_param_t *ddr_data,bool is16bitdw)
{
    int i = 0, k = 0 ,allbits = 0;
    int index_0 = 0, data_0 = 0, data0width = 0;
    int index_1 = 0, data_1 = 0, data1width = 0;
    int index_2 = 0, data_2 = 0, data2width = 0;
    int index_3 = 0, data_3 = 0, data3width = 0;
    int index_4 = 0, data_4 = 0, data4width = 0;
    int index_5 = 0, data_5 = 0, data5width = 0;
    unsigned int j = 0;

    if(!ddr_data || !data)
        return;

    if(data[0])//index mode
    {

        printf("index mode\n");
         if(is16bitdw){//16bit dw
            for(i = 1, j = 0; j < A1_EFUSE_INDEX_MODE_WIDTH; i++, j++)
                index_0 |= (data[i] & 0x1) << j;
            data0width = get_param_width(index_0);
            allbits = A1_EFUSE_INDEX_MODE_WIDTH + data0width;
            for(j = 0; j < data0width; i++, j++)
                data_0 |= (data[i] & 0x1) << j;
            get_index_ddr(index_0, data_0,ddr_data);

            for(j = 0; j < A1_EFUSE_INDEX_MODE_WIDTH; i++, j++)
                index_1 |= (data[i] & 0x1) << j;
            if(!index_1)
                goto END;

            data1width = get_param_width(index_1);
            allbits += A1_EFUSE_INDEX_MODE_WIDTH + data1width;
            for(j = 0; j < data1width; i++, j++)
                data_1 |= (data[i] & 0x1) << j;
            get_index_ddr(index_1, data_1,ddr_data);

            for(j = 0; j < A1_EFUSE_INDEX_MODE_WIDTH; i++, j++)
                index_2 |= (data[i] & 0x1) << j;
            if(!index_2)
                goto END;
            data2width = get_param_width(index_2);
            for(j = 0; j < data2width; i++, j++)
                data_2 |= (data[i] & 0x1) << j;
            get_index_ddr(index_2, data_2,ddr_data);

            allbits += A1_EFUSE_INDEX_MODE_WIDTH + data4width;
            if(allbits > (A1_EFUSE_PARAM_HAMM_NUBBIT_16BIT - 4))
                return;

            for(j = 0; j < A1_EFUSE_INDEX_MODE_WIDTH; i++, j++)
                 index_3 |= (data[i] & 0x1) << j;

            if(!index_3 )
                return;

            data3width = get_param_width(index_3);
            for(j = 0; j < data3width; i++, j++)
                data_3 |= (data[i] & 0x1) << j;
            get_index_ddr(index_3, data_3,ddr_data);

            }else{//32bit dw

            for(i = 1, j = 0; j < A1_EFUSE_INDEX_MODE_WIDTH; i++, j++)
                index_0 |= (data[i] & 0x1) << j;
            data0width = get_param_width(index_0);
            allbits = A1_EFUSE_INDEX_MODE_WIDTH + data0width;
            for(j = 0; j < data0width; i++, j++)
                data_0 |= (data[i] & 0x1) << j;
            get_index_ddr(index_0, data_0,ddr_data);

            for(j = 0; j < A1_EFUSE_INDEX_MODE_WIDTH; i++, j++)
                index_1 |= (data[i] & 0x1) << j;
            if(!index_1)
                goto END;
            data1width = get_param_width(index_1);
            allbits += A1_EFUSE_INDEX_MODE_WIDTH + data1width;
            for(j = 0; j < data1width; i++, j++)
                data_1 |= (data[i] & 0x1) << j;
            get_index_ddr(index_1, data_1,ddr_data);

            for(j = 0; j < A1_EFUSE_INDEX_MODE_WIDTH; i++, j++)
                index_2 |= (data[i] & 0x1) << j;
            if(!index_2)
                goto END;
            data2width = get_param_width(index_2);
            allbits += A1_EFUSE_INDEX_MODE_WIDTH + data2width;
            for(j = 0; j < data2width; i++, j++)
                data_2 |= (data[i] & 0x1) << j;
            get_index_ddr(index_2, data_2,ddr_data);

            for(j = 0; j < A1_EFUSE_INDEX_MODE_WIDTH; i++, j++)
                index_3 |= (data[i] & 0x1) << j;
            if(!index_3)
                goto END;
            data3width = get_param_width(index_3);
            allbits += A1_EFUSE_INDEX_MODE_WIDTH + data3width;
            for(j = 0; j < data3width; i++, j++)
                data_3 |= (data[i] & 0x1) << j;
            get_index_ddr(index_3, data_3,ddr_data);

            for(j = 0; j < A1_EFUSE_INDEX_MODE_WIDTH; i++, j++)
                index_4 |= (data[i] & 0x1) << j;
            if(!index_4)
                goto END;
            data4width = get_param_width(index_4);

            for(j = 0; j < data4width; i++, j++)
                data_4 |= (data[i] & 0x1) << j;
            get_index_ddr(index_4, data_4,ddr_data);

            allbits += A1_EFUSE_INDEX_MODE_WIDTH + data4width;
            if(allbits > (A1_EFUSE_PARAM_HAMM_NUBBIT_32BIT - 4)){
                    return;
            }

            for(j = 0; j < A1_EFUSE_INDEX_MODE_WIDTH; i++, j++)
                index_5 |= (data[i] & 0x1) << j;

            if(!index_5 )
                return;

            data5width = get_param_width(index_5);
            allbits += A1_EFUSE_INDEX_MODE_WIDTH + data5width;
            for(j = 0; j < data5width; i++, j++)
                data_5 |= (data[i] & 0x1) << j;
            get_index_ddr(index_5, data_5,ddr_data);

            }

END:
    ;

    }
    else{// fixed mode
        printf("fixed mode\n");

        memset(ddr_data->params, 0 ,sizeof(uint8_t)*(kgd_ds + 1)); //参数清0，dqs除外

        for(i = 1, j = 0; j < 4; j++, i++)
            ddr_data->params[odt_pd] |= (data[i] & 0x1) << j;
        for(j = 0; j < 4; j++, i++)
            ddr_data->params[odt_pu] |= (data[i] & 0x1) << j;
        for(j = 0; j < 4; j++, i++)
            ddr_data->params[drvcmd_pd] |= (data[i] & 0x1) << j;
        for(j = 0; j < 4; j++, i++)
            ddr_data->params[drvcmd_pu]  |= (data[i] & 0x1) << j;
        for(j = 0; j < 4; j++, i++)
            ddr_data->params[drvcmdck_pd]  |= (data[i] & 0x1) << j;
        for(j = 0; j < 4; j++, i++)
            ddr_data->params[drvcmdck_pu]  |= (data[i] & 0x1) << j;
        for(j = 0; j < 4; j++, i++)
            ddr_data->params[drvalah_pd]  |= (data[i] & 0x1) << j;
        for(j = 0; j < 4; j++, i++)
            ddr_data->params[drvalah_pu]  |= (data[i] & 0x1) << j;

        if(is16bitdw){
            ddr_data->params[drvblbh_pd] = 12;
            ddr_data->params[drvblbh_pu] = 12;
        }else{
            for(j = 0; j < 4; j++, i++)
                ddr_data->params[drvblbh_pd]  |= (data[i] & 0x1) << j;
            for(j = 0; j < 4; j++, i++)
                ddr_data->params[drvblbh_pu]  |= (data[i] & 0x1) << j;
        }

        for(j = 0; j < 4; j++, i++)
            ddr_data->params[dqA]  |= (data[i] & 0x1) << j;

        if(is16bitdw){
            ddr_data->params[dqB] = 1;
        }else{
            for(j = 0; j < 4; j++, i++)
                ddr_data->params[dqB]  |= (data[i] & 0x1) << j;
        }
        for(j = 0; j < 3; j++, i++)
            ddr_data->params[vref]  |= (data[i] & 0x1) << j;
        for(j = 0; j < 3; j++, i++)
            ddr_data->params[kgd_odt] |= (data[i] & 0x1) << j;
        for(j = 0; j < 2; j++, i++)
            ddr_data->params[kgd_ds] |= (data[i] & 0x1) << j;

        ddr_data->params[odt_pd] = A1_DDR_ODT_REMAP[ddr_data->params[odt_pd]];
        ddr_data->params[odt_pu] = A1_DDR_ODT_REMAP[ddr_data->params[odt_pu]];
        ddr_data->params[drvcmd_pd] = A1_DDR_DRVCMD_REMAP[ddr_data->params[drvcmd_pd]];
        ddr_data->params[drvcmd_pu] = A1_DDR_DRVCMD_REMAP[ddr_data->params[drvcmd_pu]];
        ddr_data->params[drvcmdck_pd] = A1_DDR_DRVCMD_REMAP[ddr_data->params[drvcmdck_pd]];
        ddr_data->params[drvcmdck_pu] = A1_DDR_DRVCMD_REMAP[ddr_data->params[drvcmdck_pu]];
        ddr_data->params[drvalah_pd] = A1_DDR_DRVDATA_REMAP[ddr_data->params[drvalah_pd]];
        ddr_data->params[drvalah_pu] = A1_DDR_DRVDATA_REMAP[ddr_data->params[drvalah_pu]];
        ddr_data->params[drvblbh_pd] = A1_DDR_DRVDATA_REMAP[ddr_data->params[drvblbh_pd]];
        ddr_data->params[drvblbh_pu] = A1_DDR_DRVDATA_REMAP[ddr_data->params[drvblbh_pu]];
        ddr_data->params[dqA] = A1_DDR_DQ_REMAP[ddr_data->params[dqA]];
        ddr_data->params[dqB] = A1_DDR_DQ_REMAP[ddr_data->params[dqB]];
        ddr_data->params[vref] = A1_DDR_VREF_REMAP[ddr_data->params[vref]];

    }
}

int check_HammingCode(uint8_t hammingCode[], int numBits ,ddr3_param_t *ddr_data,bool is16bitdw) {
	int numParityBits = check_ParityBits(numBits);
	unsigned int zero_parity = 0, pp = 0;
	int position = 0;
	int bitMask = 0;
	int parity = 0;
	int i, j;
	int dataBits[numBits];
	int dataIndex = 0;

    if(!ddr_data || !hammingCode)
        return -1;

	/*计算整体异或值，判断是否2bit错误*/
	for(i = 0; i < numBits + numParityBits; i++)
	{
		parity ^= hammingCode[i];
	}

	pp = parity ^ hammingCode[numBits + numParityBits];

	for (i = 0; i < numParityBits; i++) {
		position = (1 << i);
		bitMask = position;
		parity = 0;

		for (j = position; j <= numBits + numParityBits; j++) {
			if (j & bitMask) {
				/* 0 ^ 0 = 0; 1 ^ 0 = 1*/
				parity ^= hammingCode[j - 1];
			}
		}
		zero_parity |= parity << i;
	}

	if(zero_parity != 0)
	{
	/*
		if(pp == 0)
		{
			printf("Err 2 bit\n");
			return -1;
		}else{
			printf("Err at bit position: %d\n", zero_parity);
			hammingCode[zero_parity - 1] ^= 1;
		}
	*/
        printf("ddr hammingcode error,use default param\n");
        return -1;
	}else{
		printf("ddr hammingcode right\n");
	}

	/*从汉明码中提取数据位*/
	for (i = 0, j = 0; i < numBits + numParityBits; i++) {
		if ((i + 1) == (1 << j)) {
			j++;
		}
		else {
			dataBits[dataIndex++] = hammingCode[i];
		}
	}

	get_ddr_data(dataBits, numBits,ddr_data,is16bitdw);
	return 0;
}

int set_ddr_data(int reg1,int reg2,uint8_t data[],int numBits,bool is16bitdw)
{
	int i = 0;
	unsigned int j = 0;
    int allbit = 0;

    if(!data)
        return -1;

    for(i=0,j=32; i < 32; i++){
            data[i]=(reg1 >> --j) & 0x1;
    }

    if(true == is16bitdw)
        allbit = A1_EFUSE_PARAM_HAMM_NUBBIT_16BIT;
    else
        allbit = A1_EFUSE_PARAM_HAMM_NUBBIT_32BIT;

    for(j=32; i < allbit; i++){
        data[i] = (reg2 >> --j) & 0x1;

    }

    return 0;
}

int ddr_param_efuse_init(ddr3_param_t *ddr3_param_data, bool is16bitdw)
{
    int reg1 = 0,reg2 = 0,ret = 0;
	uint8_t data[A1_EFUSE_PARAM_HAMM_NUBBIT_32BIT] = {0};

    if(!ddr3_param_data)
        return -1;

    printf("ddr_param_efuse_init\n");

    reg1=___swab32(readl(A1_EFUSE_PARAM_REG0));
    reg2=___swab32(readl(A1_EFUSE_PARAM_REG1));

    if(reg1 == 0 && reg2 == 0){
        printf("use default param\n");
        return -1;
    }

    if(true == is16bitdw){//16bit
        set_ddr_data(reg1,reg2,data,A1_EFUSE_PARAM_HAMM_NUBBIT_16BIT,is16bitdw);
        ret=check_HammingCode(data,A1_EFUSE_PARAM_DATA_NUBBIT_16BIT+A1_EFUSE_PARAM_INDEX_MODE_BIT,ddr3_param_data,is16bitdw);
    }else{//32bit
        set_ddr_data(reg1,reg2,data,A1_EFUSE_PARAM_HAMM_NUBBIT_32BIT,is16bitdw);
        ret=check_HammingCode(data,A1_EFUSE_PARAM_DATA_NUBBIT_32BIT+A1_EFUSE_PARAM_INDEX_MODE_BIT,ddr3_param_data,is16bitdw);
    }

    if(ret){
        printf("use default param\n");
        return -2;
    }

    return 0;
}


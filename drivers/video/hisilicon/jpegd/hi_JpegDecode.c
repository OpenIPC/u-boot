#include <common.h>
#include <command.h>
#include <malloc.h>
#include <version.h>
#include <net.h>
#include <asm/io.h>
#include <asm/arch/platform.h>
#include <asm/sizes.h>
#include <config.h>
#include "jpeg_hdec_rwreg.h"
#include "hi_drv_jpeg_reg.h"

/* OpenIPC: bound on each wait for the decoder; a 1080p picture takes a few ms */
#define JPGD_TIMEOUT_MS 500

#define MAKEWORD(a, b)      ((UINT16)((unsigned char)(a)) | ((UINT16)((unsigned char)(b)) << 8))

#define FUNC_OK  0
#define FUNC_MEMORY_ERROR  1
#define FUNC_FILE_ERROR   2
#define FUNC_FORMAT_ERROR  3

#define M_SOF0  0xc0
#define M_DHT   0xc4
#define M_EOI   0xd9
#define M_SOS   0xda
#define M_DQT   0xdb
#define M_DRI   0xdd
#define M_APP0  0xe0

#define W1  2841   /* 2048*sqrt(2)*cos(1*pi/16) */
#define W2  2676   /* 2048*sqrt(2)*cos(2*pi/16) */
#define W3  2408   /* 2048*sqrt(2)*cos(3*pi/16) */
#define W5  1609   /* 2048*sqrt(2)*cos(5*pi/16) */
#define W6  1108   /* 2048*sqrt(2)*cos(6*pi/16) */
#define W7  565    /* 2048*sqrt(2)*cos(7*pi/16) */

const int Zig_Zag[8][8]=
{
{0,1,5,6,14,15,27,28},
{2,4,7,13,16,26,29,42},
{3,8,12,17,25,30,41,43},
{9,11,18,24,31,40,44,53},
{10,19,23,32,39,45,52,54},
{20,22,33,38,46,51,55,60},
{21,34,37,47,50,56,59,61},
{35,36,48,49,57,58,62,63}
};

const int unzig_zag[80] = {
  0,  1,  8, 16,  9,  2,  3, 10,
 17, 24, 32, 25, 18, 11,  4,  5,
 12, 19, 26, 33, 40, 48, 41, 34,
 27, 20, 13,  6,  7, 14, 21, 28,
 35, 42, 49, 56, 57, 50, 43, 36,
 29, 22, 15, 23, 30, 37, 44, 51,
 58, 59, 52, 45, 38, 31, 39, 46,
 53, 60, 61, 54, 47, 55, 62, 63,
 63, 63, 63, 63, 63, 63, 63, 63, /* extra entries for safety in decoder */
 63, 63, 63, 63, 63, 63, 63, 63
};

#define MAX2(x,y)       ( (x)>(y) ? (x):(y) )
#define HI_OK 0
#define HI_ERROR 1

//UINT32 LoadJpegFile(void *pImg);
int InitTag(void);
void InitTable(void);
int Jpeg_HDEDC_Uboot(void);

extern HI_VOID JPEG_HDEC_Uboot_SetDC(JHUFF_TBL * dat);
extern HI_VOID JPEG_HDEC_Uboot_SetAC(JHUFF_TBL * dat);
extern HI_VOID JPEG_HDEC_Uboot_SetDqt(int *YQtTable,int *UQtTable,int *VQtTable);


UINT32 ImgWidth = 0,ImgHeight = 0;

int SampRate_Y_H,SampRate_Y_V,SampRate_U_H,SampRate_U_V,SampRate_V_H,SampRate_V_V;
int H_YtoU,V_YtoU,H_YtoV,V_YtoV,Y_in_MCU,U_in_MCU,V_in_MCU;
//UINT8 *lpJpegBuf=0x35000000,*lp,*lpPtr;
UINT8 *lpJpegBuf,*lp,*lpPtr;
int qt_table[3][64];
int comp_num;
UINT8 comp_index[3];
UINT8 YDcIndex,YAcIndex,UVDcIndex,UVAcIndex,HufTabIndex;
int *YQtTable,*UQtTable,*VQtTable;
UINT8 MyAnd[9]={0,1,3,7,0x0f,0x1f,0x3f,0x7f,0xff};
int code_pos_table[4][16];

int code_len_table[4][16];
UINT16 code_value_table[4][256];
UINT16 huf_max_value[4][16],huf_min_value[4][16];
int BitPos,CurByte,rrun,vvalue;
int MCUBuffer[640],BlockBuffer[64];
int QtZzMCUBuffer[640];
int ycoef,ucoef,vcoef,IntervalFlag,interval = 0;
int Y[256],U[256],V[256];
int sizei,sizej;
int restart;
int iclip[1024];
int LineBytes;
int value_type = -1; 

extern unsigned char * hilogo;

extern  unsigned long jpeg_size;
extern  unsigned long jpeg_out_size;

#define JPEGD_ALAIN(u32Val, u32Align)	((u32Val +u32Align -1)&(~(u32Align-1)))


JHUFF_TBL value_ptr[2];


int Jpeg_HDEDC_Uboot(void)
{
    int result = 0;
    int l;
    ulong u32Start;
    unsigned int  u32Align       = 128;  
	unsigned int  u32Offset      = 0; 
    
	unsigned char  *pStartStreamPhy  = NULL;
    unsigned char  *pEndStreamPhy = NULL;
    unsigned char  * pUvAddr = NULL;
    unsigned int  size = 64;
    unsigned int tmpHeight = (SampRate_Y_V== 1)? (ImgHeight * 2): ImgHeight;
    unsigned int tmpWidth = (SampRate_Y_H== 1)? (ImgWidth * 2): ImgWidth;   
        
    volatile unsigned int * crgReg = (unsigned int *)JPGD_CRG_REG_PHYADDR;
    * crgReg |= JPGD_CLOCK_ON ;
	* crgReg |= JPGD_RESET_REG_VALUE;

    /* OpenIPC: bounded, a hung decoder must not stop the boot */
    u32Start = get_timer(0);
    while (JPEG_HDEC_ReadReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_START) & 0x2)
    {
        if (get_timer(u32Start) > JPGD_TIMEOUT_MS)
        {
            printf("jpegd: decoder busy\n");
            * crgReg |= JPGD_RESET_REG_VALUE;
            return HI_ERROR;
        }
    }

	
    * crgReg &= JPGD_UNRESET_REG_VALUE;
    
    LineBytes = JPEGD_ALAIN((unsigned int)ImgWidth, 64);
    JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_STRIDE, LineBytes << 16| LineBytes);

    JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_LPIXSUM1,0x80000000);    

    size = (unsigned int)(((unsigned int)tmpWidth+ 0x0f)  >> 4)  \
         | (unsigned int)(((unsigned int)tmpHeight + 0x0f) >> 4 )<< 16 ;

    JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_PICSIZE,size);

    JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_PICTYPE,value_type);
    
     JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_YSTADDR, (int)lpPtr);  
     pUvAddr = (unsigned char*)((unsigned char *)lpPtr + LineBytes * JPEGD_ALAIN((unsigned int)ImgHeight, 16));

     JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_UVSTADDR, (int)pUvAddr);  

      u32Offset = (unsigned int)lp - (unsigned int)hilogo;
     size = jpeg_size - u32Offset;   
     
     pStartStreamPhy =(unsigned char *)JPEGD_ALAIN((unsigned int)hilogo, u32Align);
     pEndStreamPhy = (unsigned char *)JPEGD_ALAIN((unsigned int)(hilogo)+jpeg_size, u32Align);
     JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_STADDR, (int)pStartStreamPhy);
     JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_ENDADDR,(int)pEndStreamPhy);   

     pStartStreamPhy = lp;
     pEndStreamPhy = (unsigned char *)((unsigned int)lp + size);
     
     JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_STADD, (int)pStartStreamPhy); 
     JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_ENDADD, (int)pEndStreamPhy);      

     JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR,JPGD_REG_OUTTYPE,0x4);     
     JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR,JPGD_REG_SCALE, 0x3c);

     JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR,JPGD_REG_DRI, restart);

     JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_SAMPLINGFACTOR,
     SampRate_Y_H << 20 | SampRate_Y_V<< 16 | SampRate_U_H << 12 | 
     SampRate_U_V<< 8 | SampRate_V_V<< 4 | SampRate_V_V
     );       
 
    for(l = 0; l < 64; l++)
    {        
         BlockBuffer[l] = YQtTable[l] + (UQtTable[l]<<8) + (VQtTable[l]<<16);
    }
    JPEG_HDEC_CpyData2Reg((HI_CHAR *)JPGD_REG_BASEADDR,BlockBuffer, JPGD_REG_QUANT,256);

    //JPEG_HDEC_CpyData2Reg(JPGD_REG_BASEADDR,qt_test, JPGD_REG_QUANT,256);

     memset(value_ptr, 0,sizeof(value_ptr));     
     for(l = 0;l < 16; l++)
     {
         value_ptr[0].bits[l+1] =(unsigned char) code_len_table[YDcIndex][l];          
         value_ptr[1].bits[l+1] = (unsigned char) code_len_table[UVDcIndex][l];      
       }
     for(l = 0;l < 256; l++)
     {
       value_ptr[0].huffval[l]=  code_value_table[YDcIndex][l]; 
       value_ptr[1].huffval[l] = code_value_table[UVDcIndex][l];  
     }        
     JPEG_HDEC_Uboot_SetDC(&value_ptr[0]);
     
     memset(value_ptr, 0,sizeof(value_ptr));     
     for(l = 0;l < 16; l++)
     {
         value_ptr[0].bits[l+1] =(unsigned char) code_len_table[YAcIndex][l];          
         value_ptr[1].bits[l+1] = (unsigned char) code_len_table[UVAcIndex][l];      
     }
     for(l = 0;l < 256; l++)
     {
       value_ptr[0].huffval[l]=  code_value_table[YAcIndex][l]; 
       value_ptr[1].huffval[l] = code_value_table[UVAcIndex][l];  
     }     
     JPEG_HDEC_Uboot_SetAC(&value_ptr[0]);    
 
     JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_INTMASK, 0x17);

     //JPEG_HDEC_WriteReg(JPGD_REG_BASEADDR, JPGD_REG_INT,0x1f);
     JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_RESUME,0x02);

    JPEG_HDEC_WriteReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_START,0x01);

    u32Start = get_timer(0);
    while (!((result = JPEG_HDEC_ReadReg((HI_CHAR *)JPGD_REG_BASEADDR, JPGD_REG_INT)) & 0x1f))
    {
        if (get_timer(u32Start) > JPGD_TIMEOUT_MS)
        {
            printf("jpegd: no end of decoding in %d ms\n", JPGD_TIMEOUT_MS);
            * crgReg |= JPGD_RESET_REG_VALUE;
            return HI_ERROR;
        }
    }

    if (result & 0x01)
    {   
        //* crgReg |= JPGD_RESET_REG_VALUE;
        //* crgReg &= JPGD_CLOCK_OFF;
       return FUNC_OK;
    }
     printf("jpegd: decoding failed (%x)\n",result);
     * crgReg |= JPGD_RESET_REG_VALUE;
     return HI_ERROR;
}


UINT32 LoadJpegFile(void *pImg)
{
    UINT32 funcret;
    lpJpegBuf = hilogo;

    InitTable();

    funcret = InitTag();
    if(funcret != FUNC_OK)    
    {
    	printf("jpegd: not a JPEG this decoder takes\n");
        return HI_ERROR;
    }

    lpPtr = pImg;    

    if((SampRate_Y_H == 0) || (SampRate_Y_V == 0) || value_type < 0)
    {
    	printf("jpegd: unsupported sampling\n");
        return HI_ERROR;
    }

    /* OpenIPC: the decoder writes stride x height (luma) and up to as much
     * chroma; never past the buffer the caller has */
    if (!ImgWidth || !ImgHeight ||
        (unsigned long long)JPEGD_ALAIN(ImgWidth, 64) * JPEGD_ALAIN(ImgHeight, 16) * 2 > jpeg_out_size)
    {
    	printf("jpegd: %ux%u does not fit the buffer\n", ImgWidth, ImgHeight);
        return HI_ERROR;
    }

    funcret = Jpeg_HDEDC_Uboot();
    return funcret == FUNC_OK ? HI_OK : HI_ERROR;
}

/*
 * OpenIPC: every read stays inside [hilogo, hilogo + jpeg_size) and every
 * table index inside its table, so a corrupt file is rejected rather than
 * read past or written past.
 */
#define JPG_NEED(p, n) do { if ((p) < lpJpegBuf || (p) + (n) > lpJpegEnd) return FUNC_FORMAT_ERROR; } while (0)

int InitTag(void)
{
    UINT32 finish;
    UINT8 id;
    int llength,i,j,k,huftab1,huftab2,huftabindex,ccount;
    UINT8 hf_table_index,qt_table_index,comnum;
    UINT8 *lptemp;
    int  temp2;
    finish = HI_ERROR;
    UINT8 *lpJpegEnd = lpJpegBuf + jpeg_size;
    value_type = -1;
    lp = lpJpegBuf + 2;   /* SOI */
    while(finish != HI_OK)
    {
        JPG_NEED(lp, 4);
        if (*lp != 0xff)
            return FUNC_FORMAT_ERROR;
        id = *(lp + 1);   
        lp += 2;       
        if (id != M_EOI && (id & 0xf8) != 0xd0)
        {
            llength = MAKEWORD(*(lp + 1),*lp);
            if (llength < 2)
                return FUNC_FORMAT_ERROR;
            JPG_NEED(lp, llength);
        }
        switch(id)
        {
            case M_APP0:
                llength = MAKEWORD(*(lp + 1),*lp);  
                lp += llength;  /* Skip JFIF segment marker */
                break;
            case M_DQT:
                temp2 = 2;
                llength = MAKEWORD(*(lp + 1), *lp);

                if (llength > 256)
                {
                    printf("M_DQT len %d is out of range!\n", llength);
                    return FUNC_FORMAT_ERROR;
                }

                qt_table_index = *(lp + 2) & 0x0f;

                if (qt_table_index >= 3)
                {
                    printf("qt_table_index err %d\n", qt_table_index);
                    return FUNC_FORMAT_ERROR;
                }

                lptemp = lp + 3;

                if (llength < 80)
                {
                    for(i = 0;i < 64;i++)
                    {
                        #ifdef HARD_DEC
                        qt_table[qt_table_index][*(unzig_zag+i)] = (int)(*(lptemp++));
                        #else
                        qt_table[qt_table_index][i] = (int)(*(lptemp++));
                        #endif
                       // printf("%d  %d,", *(unzig_zag+i), qt_table[qt_table_index][*(unzig_zag+i)]);
                    }
                    
                }
                else
                {
                    #if 1
                    while(temp2 < llength)
                    {
                 //       printf("qt_table_index  %d\n",qt_table_index);
                        for(i = 0;i < 64;i++)
                        {
                            //qt_table[qt_table_index][**(Zig_Zag)] = (int)(*(lptemp++));
                            qt_table[qt_table_index][*(unzig_zag+i)] = (int)(*(lptemp++));
                        }
                        if (temp2 + 65 >= llength)
                        {
                            break;
                        }
                        qt_table_index = (*(lptemp++)) & 0x0f;
                        if(qt_table_index >= 3)
                        {
                  //          printf("qt_table_index err %d\n",qt_table_index);
                            break;
                        }
                        temp2 += 65;
                    }
                    #else
       
                    for(i = 0;i < 64;i++)
                    {
                        qt_table[qt_table_index][i] = (int)(*(lptemp++));
                    }
                    qt_table_index = (*(lptemp++)) & 0x0f;
                    for(i = 0;i < 64;i++)
                    {
                        qt_table[qt_table_index][i] = (int)(*(lptemp++));
                    }
                    #endif
                }
  			    lp += llength; 
                break;
            case M_SOF0:     
	 		    llength = MAKEWORD(*(lp + 1),*lp);         
	 		    ImgHeight = MAKEWORD(*(lp + 4),*(lp + 3));
	 		    ImgWidth = MAKEWORD(*(lp + 6),*(lp + 5)); 
                comp_num = *(lp + 7);                  
	            if((comp_num != 1) && (comp_num != 3) || llength < 8 + 3 * comp_num ||
	               *(lp + 10) >= 3 || (comp_num == 3 && (*(lp + 13) >= 3 || *(lp + 16) >= 3)))
	            {
	                return FUNC_FORMAT_ERROR;
	            }
	            if(comp_num == 3)
	            {
    				comp_index[0] = *(lp + 8);         
    	  			SampRate_Y_H = (*(lp + 9)) >> 4;      
    				SampRate_Y_V = (*(lp + 9)) & 0x0f;    
    	  			YQtTable = (int *)qt_table[*(lp + 10)];
                                  /*  ShowMessage(IntToStr(YQtTable^)); */

    				comp_index[1] = *(lp  + 11);         /* component id */
    				SampRate_U_H = (*(lp + 12)) >> 4;     
    	  			SampRate_U_V = (*(lp + 12)) & 0x0f;   
    	  			UQtTable = (int *)qt_table[*(lp + 13)];  

    	  			comp_index[2] = *(lp + 14);         /* component id */
    	  			SampRate_V_H = (*(lp  + 15)) >> 4;    
    	  			SampRate_V_V = (*(lp + 15)) & 0x0f;   
    				VQtTable = (int *)qt_table[*(lp + 16)];                        
                }
	            else
	            {
    	  			comp_index[0] = *(lp + 8);
    				SampRate_Y_H = (*(lp + 9)) >> 4;
    	  			SampRate_Y_V = (*(lp + 9)) & 0x0f;
    	  			YQtTable = (int *)qt_table[*(lp + 10)]; 

    				comp_index[1] = *(lp + 8);
    	  			SampRate_U_H = 1;
    	  			SampRate_U_V = 1;
    	  			UQtTable = (int *)qt_table[*(lp + 10)];

    				comp_index[2] = *(lp + 8);
    				SampRate_V_H = 1;
    	  			SampRate_V_V = 1;
    	  			VQtTable = (int *)qt_table[*(lp + 10)];
	            }
            
                if (comp_num == 1)
                 {
                      if (SampRate_Y_H==SampRate_Y_V)
                      {
                            value_type = 0;
                            SampRate_Y_H = 1;
                            SampRate_Y_V = 1;                          
                            SampRate_U_H = 0;
                            SampRate_U_V = 0;                            
                            SampRate_V_H = 0;
                            SampRate_V_V = 0;

                      }
                 }
                 else if ((comp_num == 3) && (SampRate_U_H==SampRate_V_H) && (SampRate_U_V==SampRate_V_V))
                 {
                       if (SampRate_Y_H==(SampRate_U_H<<1))
                       {
                            if (SampRate_Y_V==(SampRate_U_V<<1))
                            {
                               value_type= 3;
                            }
                            else if (SampRate_Y_V==SampRate_U_V)
                            {
                                 value_type = 4;
                            }
                            
                        }
                        else if (SampRate_Y_H==SampRate_U_H)
                        {
                              if (SampRate_Y_V==(SampRate_U_V<<1))
                              {
                                   value_type = 5;
                              }
                              else if (SampRate_Y_V==SampRate_U_V)
                              {
                                   value_type = 6;
                              }
                         }

                 }                
	            lp += llength;
                break;
            case M_DHT:  /* Huffman Table(0xFF,0xC4) */
    			llength = MAKEWORD(*(lp + 1),*lp);      
				
    			if (0)//(llength < 0xd0)              
                {
    				huftab1 = (int)(*(lp + 2)) >> 4;     
    		 		huftab2 = (int)(*(lp + 2)) & 0x0f;   
    				huftabindex = huftab1 * 2 + huftab2;          
    				for(i = 0;i < 16;i++)                    
                    {
    					code_len_table[huftabindex][i] = (int)(*(lptemp++));
    	            }
    				j = 0;
    				for(i = 0;i < 16;i++)             
                    {
    					if(code_len_table[huftabindex][i] != 0)
                        {
    						k = 0;
    						while(k < code_len_table[huftabindex][i])
                            {
    							code_value_table[huftabindex][k + j] = (int)(*(lptemp++));
    							k++;
    						}
    						j += k;
    					}
    			    }
    				i = 0;
    				while(code_len_table[huftabindex][i] == 0)  
    		 		{
    		 			i++;
    		 	    }
    				for(j = 0;j < i;j++)
                    {
    					huf_min_value[huftabindex][j] = 0;            
    					huf_max_value[huftabindex][j] = 0;           
    				}
    				huf_min_value[huftabindex][i] = 0;
    				huf_max_value[huftabindex][i] = code_len_table[huftabindex][i] - 1;
    				for(j = i + 1;j < 16;j++)
                    {                                             
    					huf_min_value[huftabindex][j] = (huf_max_value[huftabindex][j - 1] + 1) << 1;
    					huf_max_value[huftabindex][j] = huf_min_value[huftabindex][j] + code_len_table[huftabindex][j] - 1;
    				}
    				code_pos_table[huftabindex][0] = 0;
    				for(j = 1;j < 16;j++)
    				{
    		  			code_pos_table[huftabindex][j] = code_len_table[huftabindex][j - 1] + code_pos_table[huftabindex][j - 1];
    		  		}
    		  		lp += llength;
                }
    			else
    			{
    	 			hf_table_index = *(lp + 2);
    				lp += 2;
    				while(hf_table_index != 0xff)
                    {
    					JPG_NEED(lp, 17);
    					if ((hf_table_index & 0xee) != 0)
    						return FUNC_FORMAT_ERROR;
    					huftab1 = (int)hf_table_index >> 4;     /* huftab1=0,1 */
    			 		huftab2 = (int)hf_table_index & 0x0f;   /* huftab2=0,1 */
    					huftabindex = huftab1 * 2 + huftab2;
    					lptemp = lp;
    					lptemp++;
    					ccount = 0;     
    					for(i = 0;i < 16;i++)
                        {
                            code_len_table[huftabindex][i] = (int)(*(lptemp++));
    						ccount = ccount + code_len_table[huftabindex][i];
    					}
    					if (ccount > 256 || ccount == 0)
    						return FUNC_FORMAT_ERROR;
    					JPG_NEED(lp, ccount + 17 + 1);
    					ccount = ccount + 17;
    					j = 0;
    					for(i = 0;i < 16;i++)
    					{
    						if(code_len_table[huftabindex][i] != 0)
                            {
    							k = 0;
    							while(k < code_len_table[huftabindex][i])
    							{
    								code_value_table[huftabindex][k + j] = (int)(*(lptemp++));
    								k++;
    							}
    							j = j + k;
    						}
    				    }
    					i = 0;
    					while(i < 15 && code_len_table[huftabindex][i] == 0)
    					{
    						i++;
    					}
    					for(j = 0;j < i;j++)
                        {
    						huf_min_value[huftabindex][j] = 0;
    						huf_max_value[huftabindex][j] = 0;
    					}
    					huf_min_value[huftabindex][i] = 0;
    					huf_max_value[huftabindex][i] = code_len_table[huftabindex][i] - 1;
    					for(j = i + 1;j < 16;j++)
                        {
    						huf_min_value[huftabindex][j] = (huf_max_value[huftabindex][j - 1] + 1) << 1;
    						huf_max_value[huftabindex][j] = huf_min_value[huftabindex][j] + code_len_table[huftabindex][j] - 1;
    					}
    					code_pos_table[huftabindex][0] = 0;
    					for(j = 1;j < 16;j++)
    					{
    						code_pos_table[huftabindex][j] = code_len_table[huftabindex][j - 1] + code_pos_table[huftabindex][j - 1];
    					}
    					lp += ccount;
    					hf_table_index = *lp;
    				}
    			}
                break;
            case M_DRI:
    			llength = MAKEWORD(*(lp + 1),*lp);
    			restart = MAKEWORD(*(lp + 3),*(lp + 2));
    			lp += llength;
                break;
            case M_SOS:    
    		    llength = MAKEWORD(*(lp + 1),*lp);
    			comnum = *(lp + 2);              
		       	if(comnum != comp_num || llength < 6 + 2 * comnum)     
                {
			        return FUNC_FORMAT_ERROR;
                }
                lptemp = lp + 3;
    			for(i = 0;i < comp_num;i++)
                {                 
    				if(*lptemp == comp_index[0])
                    {   /* 1 byte :Component id */
    					YDcIndex = (*(lptemp + 1)) >> 4;  
    					YAcIndex = ((*(lptemp + 1)) & 0x0f) + 2;
    				}
    				else
                    {
    					UVDcIndex = (*(lptemp + 1)) >> 4;   /* U,V */
    					UVAcIndex = ((*(lptemp + 1)) & 0x0f) + 2;
    				}
                    lptemp += 2;
    			}
    			if (YDcIndex > 1 || UVDcIndex > 1 || YAcIndex > 3 || UVAcIndex > 3)
    				return FUNC_FORMAT_ERROR;
    			lp += llength;
    			finish = HI_OK;
                break;
            case M_EOI:
                return FUNC_FORMAT_ERROR;
                break;
            default:
     			if((id & 0xf0) != 0xd0)
                {
    				llength = MAKEWORD(*(lp + 1),*lp);
    	 			lp += llength;
    			}
    			else
    			{
    			    lp += 2;
    			}
                break;
        }
    }
    return FUNC_OK;
}

void InitTable(void)
{
    int i,j;
	sizei = 0;
    sizej = 0;
	ImgWidth = 0;
    ImgHeight = 0;
	rrun = 0;
    vvalue = 0;
	BitPos = 0;
	CurByte = 0;
	IntervalFlag = HI_ERROR;
	restart = 0;
	for(i = 0;i < 3;i++)
	{
        for(j = 0;j < 64;j++)
        {
		    qt_table[i][j] = 0;          
	    }
	}
	comp_num = 0;
	HufTabIndex = 0;
	for(i = 0;i < 3;i++)
	{
		comp_index[i] = 0;
	}
	for(i = 0;i < 4;i++)
	{
	    for(j = 0;j < 16;j++)
        {
	    	code_len_table[i][j] = 0;
	    	code_pos_table[i][j] = 0;
	    	huf_max_value[i][j] = 0;
	    	huf_min_value[i][j] = 0;
	    }
	}
	for(i = 0;i < 4;i++)
	{
	    for(j = 0;j < 256;j++)
	    {
	        code_value_table[i][j] = 0;
        }
    }
	for(i = 0;i< 640;i++)
    {
		MCUBuffer[i] = 0;
		QtZzMCUBuffer[i] = 0;
	}
	for(i = 0;i < 64;i++)
    {
		Y[i] = 0;
		U[i] = 0;
		V[i] = 0;
		BlockBuffer[i] = 0;
	}
	ycoef = 0;
	ucoef = 0;
	vcoef = 0;
}


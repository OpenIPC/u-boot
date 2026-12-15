/*
 *      nand_ids.c
 *
 *      nand id table
 *
 *      Copyright (c) 2018 Novatek, ALL Rights Reserve
 */
#include "main.h"
#include "nand.h"
#include "constant.h"
#include "compiler.h"
#include "fuart.h"

#define _THUMB2 __attribute__((target("thumb")))


NAND_FLASH_DEV nvt_nand_ids[] = {
	//			manufactor ID			device id		  	page size(unit:bytes)	erase unit(block size, unit:bytes)	QE type
	//SPI_ID_NAND(_SNAND_MXIC_ID, 		_MXIC_SPI_NAND_1Gb, 	2048, 					0x20000, 					SPINAND_QE_FEATURE2_B0H_BIT0_TYPE1, SPINAND_2_PLANE_NONE),
	//SPI_ID_NAND(_SNAND_TOSHIBA_ID, 	0xCD, 					4096, 					0x40000, 					SPINAND_QE_NONE, SPINAND_2_PLANE_NONE),
	SPI_ID_NAND(_SNAND_DOSILICON_ID, 	_DOSILICON_NAND_1Gb, 	2048, 					0x20000, 					SPINAND_QE_FEATURE2_B0H_BIT0_TYPE1,	SPINAND_2_PLANE_NONE),
	SPI_ID_NAND(0xCD, 					0x70, 					2048, 					0x20000, 					SPINAND_QE_FEATURE2_B0H_BIT0_TYPE1,	SPINAND_2_PLANE_NONE),
	SPI_ID_NAND(0xA1, 					0xE4, 					2048, 					0x20000, 					SPINAND_QE_FEATURE2_B0H_BIT0_TYPE1,	SPINAND_2_PLANE_NONE),
	SPI_ID_NAND(_SNAND_GD_ID, 			0x51, 					2048, 					0x20000, 					SPINAND_QE_FEATURE2_B0H_BIT0_TYPE1,	SPINAND_2_PLANE_NONE),
};

#if __has_include("openipc_nand_ids.h")
/* OpenIPC's shared SPI NAND table, for a part the list above lacks */
static const struct { UINT8 mfr, dev, page_kb, ppb32, planes; } openipc_nand_ids[] = {
#include "openipc_nand_ids.h"
};
#endif

_THUMB2 BOOL nand_identify(UINT32 uiMfgID, UINT32 uiTypeID, PSPINAND_IDENTIFY pIdentify)
{
    UINT32  ui_nand_ids;
    BOOL    nand_ids_found = FALSE;
    for (ui_nand_ids = 0; ui_nand_ids < (sizeof(nvt_nand_ids) / sizeof(NAND_FLASH_DEV)); ui_nand_ids++) {
		if (uiMfgID == nvt_nand_ids[ui_nand_ids].mfr_id && uiTypeID == nvt_nand_ids[ui_nand_ids].dev_id) {
			// For SPI Nor flash only
            pIdentify->pagesize	= nvt_nand_ids[ui_nand_ids].pagesize;
            pIdentify->erasesize= nvt_nand_ids[ui_nand_ids].erasesize;
			pIdentify->qe_opt   = nvt_nand_ids[ui_nand_ids].qe_opt;
			pIdentify->plane_opt= nvt_nand_ids[ui_nand_ids].plane_opt;
			nand_ids_found      = TRUE;
            break;
		}
    }
#if __has_include("openipc_nand_ids.h")
    for (ui_nand_ids = 0; !nand_ids_found &&
         ui_nand_ids < sizeof(openipc_nand_ids) / sizeof(openipc_nand_ids[0]); ui_nand_ids++) {
        if (uiMfgID == openipc_nand_ids[ui_nand_ids].mfr &&
            uiTypeID == openipc_nand_ids[ui_nand_ids].dev) {
            pIdentify->pagesize = openipc_nand_ids[ui_nand_ids].page_kb << 10;
            pIdentify->erasesize = pIdentify->pagesize * 32 * openipc_nand_ids[ui_nand_ids].ppb32;
            pIdentify->qe_opt = SPINAND_QE_NONE;
            pIdentify->plane_opt = openipc_nand_ids[ui_nand_ids].planes ?
                SPINAND_2_PLANE_COLUMN_ADDR_BIT_12_AS_PLANE_SEL : SPINAND_2_PLANE_NONE;
            nand_ids_found = TRUE;
        }
    }
#endif
    return nand_ids_found;
}

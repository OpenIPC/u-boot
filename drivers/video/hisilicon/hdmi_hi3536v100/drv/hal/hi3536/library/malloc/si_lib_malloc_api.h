/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Part of U-Boot: the Hi3536 SDK V2.0.2.0 U-Boot 2010.06 ships this file
 * (product/hiosd/hdmi/hi3536), so it is distributed under U-Boot's
 * GPL-2.0+; carried here by OpenIPC maintainer decision. The original
 * header and copyright lines follow unchanged.
 */
/******************************************************************************
*
* Copyright 2013, Silicon Image, Inc.  All rights reserved.
* No part of this work may be reproduced, modified, distributed, transmitted,
* transcribed, or translated into any language or computer format, in any form
* or by any means without written permission of
* Silicon Image, Inc., 1140 East Arques Avenue, Sunnyvale, California 94085
*
*****************************************************************************/
/**
* @file si_lib_malloc.c
*
* @brief Dynamic memory allocation from static memory pool
*
*****************************************************************************/

#ifndef __SI_LIB_MALLOC_API_H__
#define __SI_LIB_MALLOC_API_H__

/***** #include statements ***************************************************/

#include "si_datatypes.h"

/***** public functions ******************************************************/

void* SiiLibMallocCreate( uint_t size );
void SiiLibMallocDelete( void* p );
uint_t SiiLibMallocBytesAllocatedGet( void );
void SiiLibMallocLock( void );
void SiiLibMallocDeleteAll( void );

#endif /* __SI_LIB_MALLOC_API_H__ */

/***** end of file ***********************************************************/

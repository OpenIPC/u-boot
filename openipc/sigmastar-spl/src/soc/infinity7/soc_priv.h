/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_PRIV_H
#define SOC_PRIV_H

#include "a55.h"

enum { PLL_MAIN = 1, PLL_CPU, PLL_SYS, PLL_USB0, PLL_USB1, PLL_MIU, PLL_DDR0, PLL_DDR1 };

#define PLL_TRIES	20

void pll_check(unsigned int id);
void pll_retried(unsigned int id, unsigned int tries, uint16_t got);
void soc_clocks_init(void);
uint32_t soc_disabled(void);
void soc_disabled_off(uint32_t blocks);
void soc_publish_part(void);
void soc_usb_plls(void);
void soc_clocks_switch(void);
void soc_trims(void);
void soc_ddr_init(void);
void soc_ddr_drive(void);

#endif

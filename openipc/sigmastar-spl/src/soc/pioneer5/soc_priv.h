/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_PRIV_H
#define SOC_PRIV_H

#include "a55.h"

void soc_clocks_init(void);
void soc_cpu_clock_init(void);
void soc_plls_init(void);
void soc_clocks_switch(void);
void soc_trims(void);
void rtc_latch(void);
void soc_rc_clock(void);
void soc_ddr_init(int resume);
void soc_ddr_drive(void);
uint32_t soc_ddr_size(void);
void pm51_load(void);

#endif

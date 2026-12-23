/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_PRIV_H
#define SOC_PRIV_H

#include <stdint.h>

/* a DDR type when the image is for one package, else the eFuses tell it */
#ifndef CFG_DDR_TYPE
#define CFG_DDR_TYPE		0
#define DDR_TYPE_FUSED		1
#else
#define DDR_TYPE_FUSED		0
#endif
/* whose DDR and bus settings: 0 gd156225, 1 gbf16da4, 2 g125032b, 3 g0c706bb,
   4 gfe85e62 */
#ifndef CFG_DDR_SET
#define CFG_DDR_SET		0
#endif
#define DDR_SET_OLD		(CFG_DDR_SET == 2 || CFG_DDR_SET == 3)
/* return to a suspended kernel when the PM mailbox asks for it */
#ifndef CFG_RESUME
#define CFG_RESUME		0
#endif

uint32_t efuse(unsigned int reg, unsigned int hi, unsigned int lo);

void soc_pads_init(void);
void soc_sd_idle(void);
void soc_clocks_init(void);
void soc_reset_cause(void);
void soc_arbiter_init(void);
void soc_bus_init(void);
void soc_utmi_init(void);
void soc_cpu_clock_init(void);
void soc_clocks_switch(void);
void soc_analog_trim(void);

int ddr_type(void);
const char *ddr_init(int type, int keep);
void ddr_read_calibrate(void);
void ddr_open(void);
uint32_t ddr_size(void);
int ddr_bist(uint32_t size);

int resume_wanted(void);
void resume_leave(void);

#endif

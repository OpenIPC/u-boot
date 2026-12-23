/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_PRIV_H
#define SOC_PRIV_H

/* vendor revision followed: 0 g53bc6fb, 1 g2472466, 2 gfe26698, 3 g29c2312 */
#ifndef CFG_HW_REV
#define CFG_HW_REV		0
#endif
/* 1200, 1600 or 1866 Mb/s; 0 is DDR3-2133 and DDR2-1333 */
#ifndef CFG_DDR_RATE
#define CFG_DDR_RATE		0
#endif
/* 1.5% spread spectrum on the DRAM clock */
#ifndef CFG_DDR_SPREAD
#define CFG_DDR_SPREAD		0
#endif
/* CPU JTAG on its pads */
#ifndef CFG_CPU_JTAG
#define CFG_CPU_JTAG		1
#endif
/* raise the core voltage through the regulator's feedback current */
#ifndef CFG_CORE_IDAC
#define CFG_CORE_IDAC		0
#endif
/* shorter waits, no BIST */
#ifndef CFG_FAST_INIT
#define CFG_FAST_INIT		0
#endif
/* without it the DRAM runs on the package's table values */
#ifndef CFG_DDR_TRAINING
#define CFG_DDR_TRAINING	1
#endif

/* what to start without U-Boot: 1 is Linux, 2 is an RTOS that loads Linux itself */
#ifndef CFG_FAST_BOOT
#define CFG_FAST_BOOT		0
#endif
/* U-Boot instead if: 1 a key is pressed, 2 the pad of 103E.51 is high,
   3 ota_upgrade_status in the environment is not 0 */
#ifndef CFG_FAST_BOOT_ESCAPE
#define CFG_FAST_BOOT_ESCAPE	1
#endif
/* second copy of the environment, in the partition ENV1 */
#ifndef CFG_ENV_DUAL
#define CFG_ENV_DUAL		0
#endif
/* uImage compression 5, LZ4 frames */
#ifndef CFG_LZ4
#define CFG_LZ4			0
#endif

#define REV(old, new)	(CFG_HW_REV ? (new) : (old))

#ifndef __ASSEMBLER__

#include <stdint.h>

struct ddr_type;

uint32_t efuse(unsigned int reg, unsigned int hi, unsigned int lo);

void soc_clocks_init(void);
void soc_disabled_check(void);
void soc_cpu_clock_init(void);
void soc_reset_cause(void);
void soc_bus_init(void);
void soc_clocks_switch(void);
void soc_pmu_trim(void);
void soc_core_idac(void);
void soc_analog_trim(void);
void soc_publish_package(unsigned int bond);

struct store;

void fast_boot(const struct store *from, uint32_t dram_size);
void __attribute__((noreturn)) jump_linux(uint32_t entry, uint32_t machine, uint32_t tags);
int lz4(const uint8_t *in, uint32_t in_len, uint8_t *out, uint32_t out_max);

const struct ddr_type *ddr_init(unsigned int bond);
void miupll_init(void);
uint32_t ddr_size(void);
int ddr_bist(uint32_t size);
void ddr_restart(void);
uint32_t ddr_train_read(void);
uint32_t ddr_train_write(void);
void ddr_finish(void);

#endif

#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_PRIV_H
#define SOC_PRIV_H

#ifndef __ASSEMBLER__
#include <stdint.h>
#endif

/* 3: DDR3, 4: DDR4, 5: LPDDR4X */
#ifndef CFG_DRAM
#define CFG_DRAM		3
#endif
/* start OP-TEE from the partition OPTEE and let it enter the next stage */
#ifndef CFG_OPTEE
#define CFG_OPTEE	0
#endif
/* the DRAM controller at 300 MHz or more, except when waking up (the RTC's mark or a pin) */
#ifndef CFG_AOV
#define CFG_AOV		0
#endif
/* wipe and test the whole DRAM */
#ifndef CFG_BIST
#define CFG_BIST	1
#endif
/* overdrive=0..2 in the environment: 600 MHz, 1 GHz, 1 GHz at a higher voltage */
#ifndef CFG_OVERDRIVE
#define CFG_OVERDRIVE	0
#endif
/* go back to a Linux that suspended to DRAM */
#ifndef CFG_RESUME
#define CFG_RESUME	0
#endif
/* QFN128 packages at the speed of the BGA ones */
#ifndef CFG_QFN128_2133
#define CFG_QFN128_2133		0
#endif

/* start without U-Boot: 1 Linux, 2 an RTOS, 3 an RTOS and Linux on one core each */
#ifndef CFG_FAST_BOOT
#define CFG_FAST_BOOT	0
#endif
/* U-Boot instead if: 1 a key is pressed, 2 the pin 103E.08 is low */
#ifndef CFG_FAST_BOOT_ESCAPE
#define CFG_FAST_BOOT_ESCAPE	1
#endif
/* load Linux when the RTOS has set the first of the CPU flags, it is done with the flash */
#ifndef CFG_RTOS_WAIT
#define CFG_RTOS_WAIT	0
#endif
#ifndef CFG_ENV_DUAL
#define CFG_ENV_DUAL	0
#endif
#ifndef CFG_LZ4
#define CFG_LZ4		0
#endif

#ifndef __ASSEMBLER__
uint16_t efuse(unsigned int reg, unsigned int hi, unsigned int lo);
int efuse_bit(unsigned int reg, unsigned int bit);

void soc_clocks_init(void);
void soc_flash_clocks(void);
void soc_reset_cause(void);
void soc_region_check(void);
void soc_disabled_check(void);
void soc_analog_trim(void);
void soc_pm_clocks(void);

const char *ddr_init(unsigned int bond, int resume);
void ddr_misc(void);
void ddr_trim(void);
void miupll_init(void);
uint32_t ddr_size(void);
int ddr_bist(uint32_t size);
void dram_restart(void);
int ddr_train(uint32_t size);

struct store;
const char *optee_load(const struct store *from, uint32_t dram_size, uint32_t *entry);
const struct store *slots_store(void);
void cpu_pll(uint32_t synth);
void overdrive(const struct store *from);
int resume_wanted(void);
void resume_dram(void);
void soc_usb_idle(void);
void __attribute__((noreturn)) resume_jump(void);
uint32_t monitor_install(uint32_t entry, uint32_t optee);

struct system {
	uint32_t entry, normal, machine, tags, second;
};

int systems_load(const struct store *from, uint32_t dram_size, struct system *first);
void smp_release(uint32_t start);
void fast_boot(const struct store *from, uint32_t dram_size);
void __attribute__((noreturn)) jump_linux(uint32_t entry, uint32_t machine, uint32_t tags);
int lz4(const uint8_t *in, uint32_t in_len, uint8_t *out, uint32_t out_max);
#endif

#endif

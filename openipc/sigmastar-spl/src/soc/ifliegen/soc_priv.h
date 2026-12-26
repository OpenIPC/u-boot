/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_PRIV_H
#define SOC_PRIV_H

#include <stdint.h>

/* the vendor's TF-A from the partition TF_A for Linux's PSCI, instead of monitor.c */
#ifndef CFG_TFA
#define CFG_TFA		0
#endif
/* what to start without U-Boot: 1 Linux, 2 an RTOS, 3 Linux and an RTOS on the second core */
#ifndef CFG_FAST_BOOT
#define CFG_FAST_BOOT	0
#endif
/* U-Boot instead if: 1 a key is pressed, 3 ota_upgrade_status in the environment is not 0 */
#ifndef CFG_FAST_BOOT_ESCAPE
#define CFG_FAST_BOOT_ESCAPE	1
#endif
#ifndef CFG_ENV_DUAL
#define CFG_ENV_DUAL	0
#endif
#ifndef CFG_LZ4
#define CFG_LZ4		0
#endif
/* go back to a kernel that was suspended to DRAM */
#ifndef CFG_RESUME
#define CFG_RESUME	1
#endif

/* seconds until a U-Boot that does not stop the watchdog is started again, 0 for none */
#ifndef CFG_BOOT_WATCHDOG
#define CFG_BOOT_WATCHDOG	(CFG_CHAIN_CUST ? 0 : 10)
#endif

/* open the bus to the normal world, for an OP-TEE that sets it up again */
#ifndef CFG_TZ_OPEN
#define CFG_TZ_OPEN	0
#endif
/* 0 is what the vendor's single-system loaders have, 1 the dual-system one */
#ifndef CFG_DDR_SET
#define CFG_DDR_SET	0
#endif

/* SSC385's memory modes a second time, as its SDK has it; its cameras' loaders do not */
#ifndef CFG_DDR_MODE_AGAIN
#define CFG_DDR_MODE_AGAIN	0
#endif

#define DDR_SET(first, second)	(CFG_DDR_SET ? (second) : (first))

struct store;

int nor_write(uint32_t at, uint32_t from, uint32_t len);
void slots_select(const struct store *from);
void fast_start(const struct store *from, uint32_t dram_size);
void fast_boot(const struct store *from, uint32_t dram_size);
void __attribute__((noreturn)) jump_linux(uint32_t entry, uint32_t machine, uint32_t tags);
void __attribute__((noreturn)) system_start(const struct store *from, uint32_t entry);
int lz4(const uint8_t *in, uint32_t in_len, uint8_t *out, uint32_t out_max);

uint16_t efuse(unsigned int reg, unsigned int hi, unsigned int lo);
int efuse_bit(unsigned int reg, unsigned int bit);

void soc_clocks_init(void);
void soc_flash_clocks(void);
void soc_rtc_pll(void);
void soc_reset_cause(void);
void soc_region_check(void);
void soc_disabled_check(void);
void soc_analog_trim(void);
void tz_open(uint32_t dram_size);

const char *ddr_init(unsigned int bond, int resume);
void ddr_early(void);
void ddr_misc(void);
void ddr_trim(void);
void miupll_init(void);
uint32_t ddr_size(void);
int ddr_bist(uint32_t size);
void dram_restart(void);
void ddr_clients(int open);
void qos_levels(void);
void dram_wake(void);

int resume_wanted(void);
void resume_ack(void);
void resume_dram(void);
void __attribute__((noreturn)) resume_jump(void);

void urdma_on(void);
void urdma_off(void);
void leave_marks(void);

extern const uint8_t monitor_image[], monitor_image_end[];

#endif

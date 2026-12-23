/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SOC_PRIV_H
#define SOC_PRIV_H

#include <stdint.h>

/* vendor build followed: 0 ga0090c8, 1 g8dc66fe, 2 g30af48a, 3 g9154ea4 with DDR3-1866 */
#ifndef CFG_DDR_SET
#define CFG_DDR_SET		0
#endif
#if CFG_DDR_SET < 0 || CFG_DDR_SET > 3
#error CFG_DDR_SET is 0 to 3
#endif
/* without it the 32-bit DRAM runs on the package's table values */
#ifndef CFG_DDR_TRAINING
#define CFG_DDR_TRAINING	(CFG_DDR_SET == 0)
#endif
/* look for 2 GiB through the memory controller's remap table */
#ifndef CFG_DDR_2G
#define CFG_DDR_2G		(CFG_DDR_SET == 2)
#endif
/* take the DRAM out of self-refresh when the kernel left its mark */
#ifndef CFG_RESUME
#define CFG_RESUME		0
#endif
/* W25Q128 at 104 MHz on 4 lines; sets the chip's quad enable bit, which stays */
#ifndef CFG_NOR_QUAD
#define CFG_NOR_QUAD		0
#endif

#define SET(a, b, c, d) \
	(CFG_DDR_SET == 0 ? (a) : CFG_DDR_SET == 1 ? (b) : CFG_DDR_SET == 2 ? (c) : (d))

#define ANA(n)		REG(MIU_ANA, n)
#define DIG(n)		REG(MIU_DIG, n)

#define BOND_EXTERNAL	0x27

struct ddr_board;

uint32_t efuse(unsigned int reg, unsigned int hi, unsigned int lo);

void soc_clocks_init(void);
uint32_t soc_disabled(void);
void soc_disabled_check(void);
void soc_disabled_gate(void);
void soc_pads_init(unsigned int bond);
void soc_cpu_clock_init(void);
void soc_synths_init(void);
void soc_reset_cause(void);
void soc_bus_init(void);
void soc_clocks_switch(void);
void soc_analog_trim(void);

const struct ddr_board *ddr_init(unsigned int bond, int resume);
void miupll_init(const struct ddr_board *b);
void ddr_open(void);
void ddr_restart(void);
uint32_t ddr_size(unsigned int bond);
int ddr_bist(uint32_t size);
uint32_t ddr_train_read(void);
uint32_t ddr_train_write(void);
void ddr_finish(void);

void fifo_reset(void);
void clients_mask(uint16_t group0, uint16_t others);
void resume_drive(void);
void resume_exit(void);

void soc_flash_pads(void);
void soc_nand_clock(uint8_t mhz);

#endif

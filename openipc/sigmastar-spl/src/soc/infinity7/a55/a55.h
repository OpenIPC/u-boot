/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef A55_H
#define A55_H

#include "ipl.h"
#include "load.h"
#include "regs.h"

#define FUSE(word, bit)	((word) << 4 | (bit))
#define KEEP		0xFFFF

struct trim {
	uint16_t valid, field;
	uint16_t bank, clr, dflt;
	uint8_t reg, width, shift;
};

/* the fuse field, or dflt if its valid bit is 0, to width bits of a register at shift */
#define TRIM(valid, field, width, bank, reg, shift, dflt) \
	{ valid, field, bank, ((1 << (width)) - 1) << (shift), dflt, reg, width, shift }
#define SET(bank, reg, clr, bits) \
	{ 0, 0, bank, clr, bits, reg, 0, 0 }

void trims_apply(uint32_t fuses, const struct trim *t, unsigned int n);
int drive_delta(unsigned int code);
uint16_t nudge(unsigned int v, int delta, unsigned int max);

void reset_cause(void);
void count_start(uint8_t source, uint8_t channel);

#define BDMA_FILL	0x4004
#define BDMA_COPY	0x4140
#define BDMA_PM51	0x0640

struct bdma {
	uint16_t mode, src_hi, dst_hi;
	uint32_t src, dst, len, fill;
};

void bdma_run(const struct bdma *b);
unsigned int dram_code(void);
int dram_bist(uint32_t end);
/* the BIST's end for so many MiB */
#define BIST_END(mib)	((((mib) - 1) << 16) - 0x2000)
#define DRAM_WINDOW	0x80000000u

void soc_emmc_setup(int wide);
/* after the next stage has loaded, before it starts */
void soc_loaded(void);
int soc_bootpart_init(void);
int soc_bootpart_read(uint32_t from, uint32_t to, uint32_t len);
extern const struct store bootpart_store;
extern uint32_t bootpart_dram;
uint32_t bootpart_after_uboot(void);

const char *bl31_load(uint32_t at, uint32_t dram_size, uint32_t *next);
struct bl31_args {
	uint32_t at, uboot, arm64;
};

extern struct bl31_args bl31_args;
const char *bl31_enter_with(uint32_t *entry);
void bl31_enter(void);

#endif

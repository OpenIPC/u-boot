/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef TRAIN_H
#define TRAIN_H

#include "regs.h"
#include "soc_priv.h"

#define PHY(n)		REG(DDR_PHY, n)
#define PHASE(n)	REG(DDR_PHASE, n)
#define COARSE(n)	REG(DDR_COARSE, n)

#define STEP		(1 * TICKS_1US)
/* the tests use the first three */
#define ENGINES		(CFG_DRAM == 5 ? 4 : 3)
#define TESTERS		3
#define ENGINE(e, n)	REG(engines[e], n)
#define BUS(e, n)	REG(engine_bus[e], n)
#define ENGINE_TRIES	10000

#define PATTERN_FAST	0x0F02
#define PATTERN_LOOP	0x0F1E
#define LOOP		0x0010
#define STEP_FILL	0x5AA5

#define CLOCK_CTRL	PHY(0x30)
#define CLOCK_MEASURE	2
#define CLOCK_CODE	PHY(0x33)
#define DATA_CODE	PHASE(0x61)
#define USED_CODE	PHY(0x4C)
#define CODE_TRIES	10
#define CODE_LOW	0x10
#define CODE_HIGH	0x81
#define CODE_DEFAULT	0x40
#define CODE_MAX	0x96

#define PHASE_CTRL	PHASE(0x54)
#define CTRL_AUTO	1
#define CTRL_HOLD	2

#define TRAINING	REG(EMI, 0x03)
#define TRAINING_ON	0x1000

#define LANES		4
#define SIDE		18
#define SLOTS		(2 * SIDE)
#define DM(lane)	((lane) / 2 * SIDE + 16 + (lane) % 2)
#define DQ(bit)		((bit) / 16 * SIDE + (bit) % 16)

extern const uint16_t engines[], engine_bus[];
extern uint16_t clock_code, data_code;

static inline uint16_t get(uint32_t reg, uint16_t mask)
{
	return (r16(reg) & mask) / (mask & -mask);
}

static inline void put(uint32_t reg, uint16_t mask, uint16_t v)
{
	rmw16(reg, mask, v * (mask & -mask) & mask);
}

static inline uint32_t byte_reg(uint32_t base, unsigned int i)
{
	return base + (i / 2 << 2);
}

static inline uint16_t byte_mask(unsigned int i)
{
	return i & 1 ? 0xFF00 : 0x00FF;
}

static inline uint16_t get_byte(uint32_t base, unsigned int i)
{
	return get(byte_reg(base, i), byte_mask(i));
}

static inline void put_byte(uint32_t base, unsigned int i, uint16_t v)
{
	put(byte_reg(base, i), byte_mask(i), v);
}

static inline void hold(int on)
{
	/* on DDR3 the vendor sets the other bit here; that is what those boards run with */
	rmw16(PHASE_CTRL, CTRL_HOLD, on ? (CFG_DRAM == 3 ? CTRL_AUTO : CTRL_HOLD) : 0);
}

#define WR_PHASE	PHASE(0x00)
#define RD_PHASE	PHASE(0x1A)
#define RD_PHASE_MAX	0x3F
#define WR_DQS		PHASE(0x12)
#define RD_GATE		PHY(0x4A)
#define RD_DQS(lane)	PHY(0x50 + (lane))
#define RD_DQS_MAX	0xFF
#define RD_GATE_MIN	12
#define RD_STEP		4
#define WR_STEP		2
#define WR_STEP_VREF	4

/* above it a phase counts from the middle of a coarse step */
#define PHASE_HALF	0x80
#define PHASE_LIMIT	199

#define VREF_MAX	0x7F
#define VREF_DRAM	REG(MIU_ANA2, 0x32)

struct edge {
	uint16_t first, start, end;
};

struct phases {
	uint16_t fine[SLOTS], late[SLOTS], coarse[LANES], coarse_oe[LANES];
};

struct read_eye {
	uint16_t step;
	uint16_t dqs[LANES], dq[SLOTS];
	int gate[LANES];
	uint16_t left[SLOTS], right[SLOTS];
};

struct margin {
	uint16_t least[2], sum[2];
};

uint32_t test_one(uint16_t pattern);
uint32_t test_all(void);
uint32_t test_long(void);

unsigned int coarse_max(void);
unsigned int limit(int v, unsigned int max);
uint16_t get_late(unsigned int slot);
void put_late(unsigned int slot, int on);
uint16_t get_nibble(uint32_t reg, unsigned int lane);
void put_nibble(uint32_t reg, unsigned int lane, uint16_t v);
void put_coarse_dq(unsigned int lane, unsigned int v);
void put_coarse_dqs(unsigned int lane, unsigned int v);
int phase_taps(uint16_t phase);
uint16_t taps_phase(unsigned int taps);
void phase_move(uint16_t *coarse, uint16_t *phase, int by);
void phases_get(struct phases *p);
void same_halves(uint16_t *v);
void phases_put(const struct phases *p);
unsigned int lane_slot(unsigned int lane, unsigned int i);

void write_train(uint16_t *least, uint16_t *sum, int only_look);
void read_train(struct margin *m, int only_look);
void write_shift(int by);
int strobe_level(void);
void read_vref_train(void);
int thin(const struct margin *m);

/* a search of the best reference voltage in a mode register of the DRAM */
struct vref_climb {
	void (*set)(uint16_t v);
	void (*look)(uint16_t *least, uint16_t *sum);
	int least, sum, at;
	uint16_t best;
};

uint16_t vref_move(uint16_t v, int by);
uint16_t vref_try(struct vref_climb *s, uint16_t v, int by, int at);
void vref_climb(struct vref_climb *s, uint16_t v, int step);
void write_look(uint16_t *least, uint16_t *sum);
int lp4_train(void);

#endif

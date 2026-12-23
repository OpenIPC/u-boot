/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ddr.h"
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"
#include "../../../xz/xz_config.h"
#include "train.h"

#if CFG_DRAM == 5

#define MR(n)		REG(DDR_CTL, n)
#define MR_CTRL		MR(0x10)
#define MR_WHAT		MR(0x11)
#define MR_VALUE	MR(0x12)
#define MR_STATE	MR(0x15)
#define MR_TRIES	1001

#define MR11		11
#define MR12		12
#define MR13		13
#define MR14		14
#define MR18		18
#define MR19		19
#define MR23		23
#define OSC_TIME	0x40
#define OSC_START	0x4B

#define VREF_CA		REG(MIU_ANA2, 0x30)
#define VREF_DQ		REG(MIU_ANA2, 0x31)
#define POWER		REG(EMI, 0x00)
#define TERMINATION	REG(EMI, 0x0B)
#define OSC_USED	PHASE(0x14)

/* command and select phases: a fine one, a late bit for six of them, one coarse step for all */
#define CA_BITS		6
#define CA_PHASES	28
#define CA_PHASE	PHASE(0x3D)
#define CA_LATE		COARSE(0x00)
#define CA_COARSE	PHASE(0x51)
#define CS_PHASE	PHASE(0x4B)
#define CS_COARSE	PHASE(0x50)
#define CA_STEP		4

#define STROBE_STEP	2
#define STROBE_SLACK	4

#define GATE_COARSE	PHASE(0x35)
#define GATE_MID	PHASE(0x37)
#define GATE_PHASE	PHASE(0x39)
#define GATE_STEP	2
#define GATE_BACK	2

/* read offsets of the receivers and what they are found with */
#define OFFSET_MODE	PHY(0x71)
#define OFFSET_PAIR	PHY(0x6A)
#define OFFSET_LEVEL	PHY(0x75)
#define OFFSET_ABOVE	COARSE(0x0F)
#define OFFSET_VREF	0x58
#define OFFSET_LANES	7
#define OFFSET_ADD	3

static int mr_wait(uint16_t bits)
{
	unsigned int n;

	for (n = 0; n < MR_TRIES; n++) {
		if ((r16(MR_STATE) & bits) == bits)
			return 0;
		delay_ticks(STEP);
	}
	return -1;
}

static void mr_send(uint16_t what, int wait)
{
	w16(MR_WHAT, what);
	w16(MR_CTRL, 0x8010);
	if (wait && mr_wait(1))
		print("mode register write is late\r\n");
	w16(MR_CTRL, 0x8100);
	w16(MR_CTRL, 0x8000);
}

static uint16_t mr_read(unsigned int n)
{
	uint16_t v;

	w16(MR_CTRL, 0x8108);
	w16(MR_CTRL, 0x8008);
	w16(MR_WHAT, n << 8);
	w16(MR_CTRL, 0x8018);
	if (mr_wait(3))
		print("mode register read is late\r\n");
	v = r16(MR_VALUE) & 0xFF;
	delay_ticks(10 * STEP);
	w16(MR_CTRL, 0x8005);
	w16(MR_CTRL, 0x8108);
	w16(MR_CTRL, 0x8008);
	return v;
}

/* one bit after the other: the level where the comparator turns */
static void approach(uint32_t reg, uint16_t mask)
{
	unsigned int bit = 0;
	uint16_t v, above;

	while ((mask / (mask & -mask)) >> bit)
		bit++;
	bit--;
	put(reg, mask, 1u << bit);
	for (;;) {
		delay_ticks(TICKS_1MS);
		v = get(reg, mask);
		above = r16(OFFSET_ABOVE) >> 15;
		if (!bit)
			break;
		put(reg, mask, v + (1u << (bit - 1)) - (above << bit));
		bit--;
	}
	put(reg, mask, v + 1 - above);
}

static void receivers_calibrate(void)
{
	uint16_t vref[2], mode, was[12], pair, low, high;
	unsigned int i, n;

	vref[0] = r16(COARSE(0x66));
	vref[1] = r16(COARSE(0x67));
	mode = r16(OFFSET_MODE);
	was[0] = r16(PHY(0x6B));
	was[1] = r16(OFFSET_PAIR);
	was[2] = r16(OFFSET_LEVEL);
	for (i = 0; i < OFFSET_LANES; i++)
		was[3 + i] = r16(PHY(0x23 + i));
	was[10] = r16(PHY(0x16));
	was[11] = r16(PHY(0x0D));

	w8(COARSE(0x66), OFFSET_VREF);
	w8(COARSE(0x66) + 1, OFFSET_VREF);
	w8(COARSE(0x67) + 1, OFFSET_VREF);
	w8(PHY(0x6B), 0);
	w16(OFFSET_MODE, 0x0E04);
	put(PHY(0x6B), 0x1F, 0);
	put(OFFSET_PAIR, 0x1F, 0);
	put(OFFSET_PAIR, 0x1F00, 0);
	approach(OFFSET_LEVEL, 0x7F00);
	w16(OFFSET_MODE, 0x0A0B);
	approach(OFFSET_PAIR, 0x1F00);
	w16(OFFSET_MODE, 0x0601);
	approach(OFFSET_PAIR, 0x1F);
	w16(OFFSET_MODE, 0x1C00);

	pair = r16(OFFSET_PAIR);
	high = pair >> 8 & 0x1F;
	low = limit((pair & 0x1F) + OFFSET_ADD, 0x1F);
	for (i = 0; i < OFFSET_LANES; i++) {
		put(PHY(0x23 + i), 0x1F00, high);
		put(PHY(0x23 + i), 0x1F, low);
	}
	put(PHY(0x16), 0xE000, low >> 4 ? 7 : 0);
	put(PHY(0x0D), 0x0FFF, (low & 0xF) * 0x111);
	put(COARSE(0x66), 0x007F, vref[0]);
	put(COARSE(0x66), 0x7F00, vref[0] >> 8);
	put(COARSE(0x67), 0x7F00, vref[1] >> 8);
	if (!test_one(PATTERN_FAST))
		return;
	w16(OFFSET_MODE, mode);
	put(PHY(0x6B), 0x1F, was[0]);
	put(OFFSET_PAIR, 0x1F, was[1]);
	put(OFFSET_PAIR, 0x1F00, was[1] >> 8);
	put(OFFSET_LEVEL, 0x7F00, was[2] >> 8);
	for (i = 0; i < OFFSET_LANES; i++) {
		put(PHY(0x23 + i), 0x1F00, was[3 + i] >> 8);
		if (i == 2 || i == OFFSET_LANES - 1)
			for (n = i == 2 ? 0 : 3; n <= i; n++)
				put(PHY(0x23 + n), 0x1F, was[3 + n]);
	}
	put(PHY(0x16), 0xE000, was[10] >> 13);
	put(PHY(0x0D), 0x0FFF, was[11]);
}

/* the DRAM's own delay from strobe to data is only noted: the training finds the place */
static void oscillator_note(void)
{
	uint16_t old = r16(OSC_USED), now;

	w16(OSC_USED, 0);
	mr_send(MR23 << 8 | OSC_TIME, 1);
	w16(MR_WHAT, OSC_START);
	w16(MR_CTRL, 0x8019);
	if (mr_wait(1))
		print("the DRAM's oscillator does not start\r\n");
	w16(MR_CTRL, 0x8109);
	w16(MR_CTRL, 0x8009);
	delay_ticks(STEP);
	delay_ticks(10 * STEP);
	now = mr_read(MR18);
	now |= mr_read(MR19) << 8;
	if (now)
		rmw16(PHASE_CTRL, 0, CTRL_AUTO);
	else
		print("the DRAM's oscillator reads as 0\r\n");
	w16(OSC_USED, now ? now : old);
}

struct ca {
	uint16_t cs_coarse, cs_phase, coarse;
	uint16_t phase[CA_PHASES], late;
};

static uint8_t vref_ca;

static void ca_get(struct ca *c)
{
	unsigned int i;

	c->cs_coarse = get(CS_COARSE, 7);
	c->cs_phase = get(CS_PHASE, 0xFF);
	c->coarse = get(CA_COARSE, 7);
	for (i = 0; i < CA_PHASES; i++)
		c->phase[i] = get_byte(CA_PHASE, i);
	c->late = r16(CA_LATE) & 0x0FFF;
}

static void ca_put(const struct ca *c, int select)
{
	unsigned int i;

	if (select) {
		put(CS_COARSE, 7, c->cs_coarse);
		put(CS_PHASE, 0xFF, c->cs_phase);
	}
	put(CA_COARSE, 7, c->coarse);
	for (i = 0; i < CA_PHASES; i++)
		put_byte(CA_PHASE, i, c->phase[i]);
	for (i = 0; i < 12; i++)
		put(CA_LATE, 1u << i, c->late >> i);
}

/* commands with other phases may have confused the DRAM: reset it and set it up again */
static void lp4_restart(void)
{
	static const uint8_t order[] = { 0, 1, 3, 2 };
	unsigned int i;
	uint16_t dq = r16(PHY(0x0D)), ctrl = r16(PHY(0x16)), a = r16(PHY(0x5E)), b = r16(PHY(0x5F));
	uint16_t phases = r16(PHASE_CTRL), rd = r16(PHY(0x24)), rd2 = r16(PHY(0x25)), odt;

	rmw8(POWER, 0x0F, 0);
	rmw8(REG(EMI, 0x0F), 0, 1);
	rmw8(PHY(0x5A) + 1, 0, 0x80);
	delay_ticks(STEP);
	rmw8(REG(EMI, 0x0F), 1, 0);
	rmw8(PHY(0x5A) + 1, 0x80, 0);
	rmw8(PHY(0x00), 0, 0x10);
	rmw8(PHY(0x00) + 1, 0, 0x20);
	rmw8(PHY(0x00), 0x10, 0);
	rmw8(PHY(0x00) + 1, 0x20, 0);
	w16(PHY(0x0C), 0);
	w16(PHY(0x3E), 0);
	w16(PHY(0x7E), 0);
	w16(PHY(0x0D), 0x8000);
	w16(PHY(0x16), 0x0100);
	w16(PHY(0x5E), 0);
	w16(PHY(0x5F), 0);
	w16(PHASE_CTRL, 0);
	w16(PHY(0x24), 0x1F1F);
	w16(PHY(0x25), 0x1F1F);
	w8(TERMINATION, 3);
	w8(VREF_CA, 0x5D);
	w16(PHY(0x0F), 5);
	w16(PHY(0x0F), 0xF);
	w16(PHY(0x0F), 5);
	rmw8(POWER, 0x0F, 0);
	delay_ticks(200 * STEP);
	rmw8(POWER, 0x0F, 0x8);
	rmw8(POWER, 0x0F, 0xC);
	for (i = 0; i < 3; i++)
		delay_ticks(STEP);
	delay_ticks(2 * TICKS_1MS);
	rmw8(POWER, 0x0F, 0xE);
	delay_ticks(2 * STEP);
	rmw8(POWER, 0, 0xF);
	delay_ticks(15 * STEP);
	w16(PHY(0x0D), dq);
	w16(PHY(0x16), ctrl);
	w16(PHY(0x5E), a);
	w16(PHY(0x5F), b);
	w16(PHASE_CTRL, phases);
	mr_send(MR13 << 8, 0);
	mr_send(MR12 << 8 | vref_ca, 0);
	w8(VREF_CA, vref_ca);
	odt = r16(TERMINATION) >> 8;
	mr_send(MR11 << 8 | odt, 0);
	w8(TERMINATION, odt);
	w16(PHY(0x24), rd);
	w16(PHY(0x25), rd2);
	for (i = 0; i < ENGINES; i++)
		w16(BUS(order[i], 0x59), 0xE000);
	for (i = 0; i < ENGINES; i++)
		w16(BUS(order[i], 0x59), 0xE001);
	for (i = 0; i < ENGINES; i++)
		w16(ENGINE(order[i], 0x59), 0);
	delay_ticks(STEP);
	for (i = 0; i < ENGINES; i++)
		w16(ENGINE(order[i], 0x59), 0x10);
	for (i = 0; i < ENGINES; i++)
		w16(ENGINE(order[i], 0x59), 0x11);
}

/* how far the chip select can move */
static unsigned int cs_sweep(const struct ca *was, int way)
{
	unsigned int n, width = 0, most = data_code * 3 / 2;
	uint16_t coarse = was->cs_coarse, phase = was->cs_phase, old;

	for (n = 0; n < most; n += CA_STEP) {
		old = coarse;
		phase_move(&coarse, &phase, n ? way * CA_STEP : 0);
		if (coarse > old && way < 0)
			break;
		hold(1);
		put(CS_PHASE, 0xFF, phase);
		put(CS_COARSE, 7, coarse);
		hold(0);
		delay_ticks(STEP);
		if (old != coarse)
			lp4_restart();
		if (test_all())
			break;
		width = n + CA_STEP;
	}
	put(CS_COARSE, 7, was->cs_coarse);
	put(CS_PHASE, 0xFF, was->cs_phase);
	lp4_restart();
	return width;
}

/* how far one command bit can move while the others stay */
static unsigned int ca_sweep(const struct ca *was, unsigned int bit, int way)
{
	unsigned int n, i, width = 0, most = data_code * 3 / 2;
	uint16_t coarse = was->coarse, phase = was->phase[bit], old, late = was->late & 0x3F;
	uint16_t others = 0x3F & ~(1u << bit), self = 1u << bit;

	for (n = 0; n < most; n += CA_STEP) {
		old = coarse;
		phase_move(&coarse, &phase, n ? way * CA_STEP : 0);
		if (way < 0 && coarse > old)
			break;
		if (coarse != old && way > 0) {
			if (late & self)
				break;
			late |= self;
			coarse--;
		} else if (coarse != old && late & self) {
			late &= ~self;
			coarse++;
		} else if (coarse != old) {
			if (late & others)
				break;
			late |= others;
			hold(1);
			for (i = 0; i < CA_BITS; i++)
				if (i != bit)
					put(CA_LATE, 1u << i, 1);
			hold(0);
			delay_ticks(STEP);
		}
		hold(1);
		put_byte(CA_PHASE, bit, phase);
		put(CA_COARSE, 7, coarse);
		put(CA_LATE, self, late >> bit & 1);
		hold(0);
		delay_ticks(STEP);
		if (old != coarse)
			lp4_restart();
		if (test_all())
			break;
		width = n + CA_STEP;
	}
	ca_put(was, 0);
	lp4_restart();
	return width;
}

enum { CENTRE_CA, CENTRE_CS, ONLY_LOOK };

static int ca_centre(const struct ca *was, const int *middle)
{
	unsigned int i, least = ~0u, k = data_code;
	uint16_t late = 0;
	int taps[CA_BITS];

	for (i = 0; i < CA_BITS; i++) {
		taps[i] = ((was->late >> i & 1) + was->coarse) * k +
			  phase_taps(was->phase[i]) + middle[i];
		if (taps[i] < 0)
			return -1;
		if ((unsigned int)taps[i] < least)
			least = taps[i];
	}
	for (i = 0; i < CA_BITS; i++) {
		taps[i] -= least / k * k;
		if (taps[i] >= (int)k) {
			taps[i] -= k;
			late |= 1u << i;
		}
		if (taps[i] >= (int)k)
			return -1;
	}
	hold(1);
	for (i = 0; i < CA_BITS; i++) {
		put_byte(CA_PHASE, i, taps_phase(taps[i]));
		put(CA_LATE, 1u << i, late >> i & 1);
	}
	put(CA_COARSE, 7, least / k);
	return 0;
}

static int cs_centre(const struct ca *was, int middle)
{
	uint16_t coarse = was->cs_coarse, phase = was->cs_phase;

	phase_move(&coarse, &phase, middle);
	if (middle < 0 && coarse > was->cs_coarse)
		return -1;
	hold(1);
	put(CS_PHASE, 0xFF, phase);
	put(CS_COARSE, 7, coarse);
	return 0;
}

static void ca_train(int what, uint16_t *least, uint16_t *sum)
{
	unsigned int i, up[CA_BITS], down[CA_BITS], bits = what == CENTRE_CS ? 1 : CA_BITS;
	int middle[CA_BITS], bad = 0;
	struct ca was;

	ca_get(&was);
	for (i = 0; i < bits; i++)
		up[i] = what == CENTRE_CS ? cs_sweep(&was, 1) : ca_sweep(&was, i, 1);
	ca_put(&was, 1);
	lp4_restart();
	for (i = 0; i < bits; i++)
		down[i] = what == CENTRE_CS ? cs_sweep(&was, -1) : ca_sweep(&was, i, -1);
	*least = 0xFFFF;
	*sum = 0;
	for (i = 0; i < bits; i++) {
		uint16_t width;

		up[i] -= up[i] ? CA_STEP : 0;
		down[i] -= down[i] ? CA_STEP : 0;
		width = up[i] + down[i];
		middle[i] = ((int)up[i] - (int)down[i]) / 2;
		if (width < *least)
			*least = width;
		*sum += width;
	}
	if (!*least)
		*sum = 0;
	if (!*least || what == ONLY_LOOK)
		bad = 1;
	else if (what == CENTRE_CS)
		bad = cs_centre(&was, middle[0]);
	else
		bad = ca_centre(&was, middle);
	if (bad) {
		ca_put(&was, 1);
	} else {
		hold(0);
		delay_ticks(STEP);
	}
	test_all();
}

static void ca_look(uint16_t *least, uint16_t *sum)
{
	ca_train(ONLY_LOOK, least, sum);
}

static void mr12_set(uint16_t v)
{
	mr_send(MR12 << 8 | (v & 0xFF), 1);
	vref_ca = v;
}

static void mr14_set(uint16_t v)
{
	mr_send(MR14 << 8 | (v & 0xFF), 1);
}

static uint16_t vref_best(struct vref_climb *s, uint16_t v)
{
	s->least = s->sum = s->at = -1;
	v = vref_try(s, v, 0, 0);
	vref_climb(s, v, 4);
	vref_climb(s, s->best, 2);
	return s->best;
}

static void commands_train(uint16_t *least)
{
	struct vref_climb s = { .set = mr12_set, .look = ca_look };
	uint16_t dq = get(PHY(0x0D), 0x0FFF), ctrl = get(PHY(0x16), 0xE000), sum;
	uint16_t more = r16(COARSE(0x60)), used = get(VREF_CA, 0xFF), v;

	rmw16(PHASE_CTRL, CTRL_AUTO, 0);
	v = mr_read(MR12);
	v = vref_best(&s, v ? v : used);
	mr_send(MR12 << 8 | (v & 0xFF), 1);
	put(VREF_CA, 0xFF, v);
	ca_train(CENTRE_CA, &least[0], &sum);
	ca_train(CENTRE_CS, &least[1], &sum);
	mr_send(MR13 << 8, 1);
	w16(MR_WHAT, MR12 << 8 | get(VREF_CA, 0xFF));
	w16(MR_CTRL, 0x8010);
	mr_wait(1);
	delay_ticks(10 * STEP);
	w16(MR_CTRL, 0x8100);
	w16(MR_CTRL, 0x8000);
	put(PHY(0x16), 0xE000, ctrl);
	put(PHY(0x0D), 0x0FFF, dq);
	w16(COARSE(0x60), more);
}

struct strobes {
	uint16_t phase[LANES], coarse[LANES], coarse_oe[LANES];
	uint16_t dq_oe[LANES];
	struct phases dq;
};

static void strobes_get(struct strobes *s)
{
	unsigned int i;

	for (i = 0; i < LANES; i++) {
		s->phase[i] = get_byte(WR_DQS, i);
		s->coarse[i] = get_nibble(PHASE(0x16), i);
		s->coarse_oe[i] = get_nibble(PHASE(0x19), i);
	}
	phases_get(&s->dq);
}

static void strobes_put(const struct strobes *s)
{
	unsigned int i;

	for (i = 0; i < LANES; i++)
		put_byte(WR_DQS, i, s->phase[i]);
	for (i = 0; i < LANES; i++)
		put_nibble(PHASE(0x16), i, s->coarse[i]);
	for (i = 0; i < LANES; i++)
		put_nibble(PHASE(0x19), i, s->coarse_oe[i]);
	for (i = 0; i < SLOTS; i++)
		put_byte(WR_PHASE, i, s->dq.fine[i]);
	for (i = 0; i < LANES; i++)
		put_nibble(PHASE(0x17), i, s->dq.coarse[i]);
	for (i = 0; i < LANES; i++)
		put_nibble(PHASE(0x18), i, s->dq.coarse_oe[i]);
	for (i = 0; i < SLOTS; i++)
		put_late(i, s->dq.late[i]);
}

static int strobe_move(const struct strobes *was, const int *by, uint32_t skip)
{
	unsigned int lane;

	for (lane = 0; lane < LANES; lane++) {
		int taps = was->coarse[lane] * data_code + phase_taps(was->phase[lane]) + by[lane];

		if (skip >> 8 * lane & 0xFF)
			continue;
		if (taps < 0 || (unsigned int)taps / data_code > coarse_max())
			return -1;
		put_byte(WR_DQS, lane, taps_phase(taps % data_code));
		put_coarse_dqs(lane, taps / data_code);
	}
	return 0;
}

static int data_move(const struct strobes *was, const int *by, uint32_t skip)
{
	unsigned int lane, i, slot, least[LANES], k = data_code;
	int taps[SLOTS];

	for (lane = 0; lane < LANES; lane++) {
		least[lane] = 0xFFFF;
		for (i = 0; i < 9 && !(skip >> 8 * lane & 0xFF); i++) {
			slot = lane_slot(lane, i);
			taps[slot] = (was->dq.coarse[lane] + was->dq.late[slot]) * k +
				     phase_taps(was->dq.fine[slot]) + by[lane];
			if (taps[slot] < 0)
				return -1;
			if ((unsigned int)taps[slot] < least[lane])
				least[lane] = taps[slot];
		}
	}
	for (lane = 0; lane < LANES; lane++) {
		if (skip >> 8 * lane & 0xFF)
			continue;
		if (least[lane] / k > coarse_max())
			return -1;
		for (i = 0; i < 9; i++) {
			unsigned int v, late;

			slot = lane_slot(lane, i);
			v = taps[slot] - least[lane] / k * k;
			if (v >= 2 * k)
				return -1;
			late = v >= k;
			if (get_late(slot) != late)
				put_late(slot, late);
			put_byte(WR_PHASE, slot, taps_phase(late ? v - k : v));
		}
		put_coarse_dq(lane, least[lane] / k);
	}
	return 0;
}

/* strobe and data together against the clock */
static void strobe_sweep(const struct strobes *was, int way, uint16_t *width)
{
	unsigned int n, lane;
	uint32_t failed = 0;
	int by[LANES];

	memset(width, 0, LANES * sizeof(*width));
	for (n = 0; n <= 2u * data_code; n += STROBE_STEP) {
		for (lane = 0; lane < LANES; lane++)
			by[lane] = way * (int)n;
		if (strobe_move(was, by, failed) || data_move(was, by, failed))
			return;
		failed |= test_all();
		for (lane = 0; lane < LANES; lane++)
			if (!(failed >> 8 * lane & 0xFF))
				width[lane] = n;
		if (failed & 0xFF && failed & 0xFF00 && failed & 0xFF0000 && failed >> 24)
			return;
	}
}

static uint16_t strobe_train(void)
{
	uint16_t up[LANES], down[LANES], least = 0xFFFF;
	int by[LANES], bad;
	struct strobes was;
	unsigned int lane;

	strobes_get(&was);
	same_halves(was.dq.fine);
	same_halves(was.dq.late);
	strobe_sweep(&was, -1, down);
	strobes_put(&was);
	strobe_sweep(&was, 1, up);
	strobes_put(&was);
	for (lane = 0; lane < LANES; lane++) {
		if (up[lane] + down[lane] < least)
			least = up[lane] + down[lane];
		by[lane] = ((int)up[lane] - (int)down[lane]) / 2;
		if (by[lane] >= -STROBE_SLACK && by[lane] <= STROBE_SLACK)
			by[lane] = 0;
	}
	bad = strobe_move(&was, by, 0);
	bad |= data_move(&was, by, 0);
	if (bad || test_all()) {
		print("strobe training failed\r\n");
		strobes_put(&was);
	}
	return least;
}

struct gates {
	uint16_t coarse[LANES], mid[LANES], phase[LANES];
};

/* a middle step is a data step, a coarse one is half a burst's or a quarter */
static unsigned int mid_steps(void)
{
	return coarse_max() == 15 ? 4 : 2;
}

static void gates_pulse(void)
{
	delay_ticks(STEP);
	w16(PHY(0x0F), 5);
	delay_ticks(STEP);
	w16(PHY(0x0F), 0xF);
	delay_ticks(STEP);
	w16(PHY(0x0F), 5);
	delay_ticks(STEP);
}

static void gate_put(const struct gates *g, unsigned int lane)
{
	put_byte(GATE_PHASE, lane, g->phase[lane]);
	put_nibble(GATE_MID, lane, g->mid[lane]);
	put(byte_reg(GATE_COARSE, lane), lane & 1 ? 0x1F00 : 0x1F, g->coarse[lane]);
}

static void gates_put(const struct gates *g)
{
	unsigned int lane;

	hold(1);
	for (lane = 0; lane < LANES; lane++)
		gate_put(g, lane);
	hold(0);
	delay_ticks(STEP);
	gates_pulse();
}

static int gates_back(struct gates *g, unsigned int by)
{
	unsigned int lane, steps = mid_steps();

	for (lane = 0; lane < LANES; lane++) {
		int v = g->coarse[lane] * steps + g->mid[lane] - by;

		if (v < 0)
			return -1;
		g->coarse[lane] = v / steps;
		g->mid[lane] = v % steps;
	}
	return 0;
}

/* the read gates open as late as they can, less two steps */
static void gates_train(void)
{
	struct gates was, now, good;
	unsigned int lane, n, steps = mid_steps(), done = 0;
	uint32_t failed = 0;

	for (lane = 0; lane < LANES; lane++) {
		was.coarse[lane] = get(byte_reg(GATE_COARSE, lane), lane & 1 ? 0x1F00 : 0x1F);
		was.mid[lane] = get(GATE_MID, 7 << 4 * lane);
		was.phase[lane] = get_byte(GATE_PHASE, lane);
	}
	rmw16(PHASE_CTRL, 0, CTRL_AUTO);
	now = good = was;
	for (n = 0; n <= 3u * data_code; n += GATE_STEP) {
		failed |= test_all();
		if (done != 0xF) {
			for (lane = 0; lane < LANES; lane++) {
				if (failed >> 8 * lane & 0xFF)
					done |= 1 << lane;
				if (done >> lane & 1)
					continue;
				good.coarse[lane] = now.coarse[lane];
				good.mid[lane] = now.mid[lane];
				good.phase[lane] = now.phase[lane];
				phase_move(&now.mid[lane], &now.phase[lane], GATE_STEP);
			}
			for (lane = 0; lane < LANES; lane++) {
				now.coarse[lane] += now.mid[lane] / steps;
				now.mid[lane] %= steps;
			}
			hold(1);
			for (lane = 0; lane < LANES; lane++) {
				if (done >> lane & 1)
					continue;
				gate_put(&now, lane);
				if (now.coarse[lane] > was.coarse[lane] + 4)
					now.coarse[lane] = was.coarse[lane];
			}
			hold(0);
			delay_ticks(STEP);
			gates_pulse();
		}
		if (done == 0xF || failed == ~0u)
			break;
	}
	if (!gates_back(&good, GATE_BACK)) {
		gates_put(&good);
		gates_put(&good);
		if (!test_all())
			return;
	}
	print("read gate training failed\r\n");
	for (lane = 0; lane < LANES; lane++) {
		put(byte_reg(GATE_COARSE, lane), lane & 1 ? 0x1F00 : 0x1F, was.coarse[lane]);
		put_nibble(GATE_MID, lane, was.mid[lane]);
		put_byte(GATE_PHASE, lane, was.phase[lane]);
	}
	gates_pulse();
}

static int find_eyes(void)
{
	uint16_t least, sum, ca[2];
	struct margin m;

	read_train(&m, 0);
	if (!test_long())
		return 0;
	write_train(&least, &sum, 0);
	if (!test_long())
		return 0;
	read_train(&m, 0);
	if (!test_long())
		return 0;
	commands_train(ca);
	if (!test_long())
		return 0;
	strobe_train();
	return test_long() ? -1 : 0;
}

static int too_thin(const uint16_t *ca)
{
	return ca[0] < data_code * 6 / 5 || ca[1] < data_code * 6 / 5;
}

int lp4_train(void)
{
	struct vref_climb s = { .set = mr14_set, .look = write_look };
	uint16_t least, sum, ca[2], v, used;
	struct margin m;

	receivers_calibrate();
	oscillator_note();
	if (strobe_level() && find_eyes())
		return -1;
	if (strobe_train() <= clock_code && strobe_train() < clock_code)
		print("strobe window is thin\r\n");
	if (test_one(PATTERN_LOOP))
		return -1;
	commands_train(ca);
	if (too_thin(ca)) {
		commands_train(ca);
		if (too_thin(ca))
			print("command window is thin\r\n");
	}
	v = mr_read(MR14);
	used = get(VREF_DQ, 0xFF);
	v = vref_best(&s, v ? v : used);
	mr14_set(v);
	put(VREF_DQ, 0xFF, v);
	write_train(&least, &sum, 0);
	if (least < data_code / 2) {
		write_train(&least, &sum, 0);
		if (least < data_code / 2)
			print("write window is thin\r\n");
	}
	if (test_one(PATTERN_LOOP))
		return -1;
	read_vref_train();
	read_train(&m, 0);
	if (thin(&m)) {
		read_train(&m, 0);
		if (thin(&m))
			print("read window is thin\r\n");
	}
	if (test_one(PATTERN_LOOP))
		return -1;
	gates_train();
	return test_one(PATTERN_LOOP) ? -1 : 0;
}

#endif

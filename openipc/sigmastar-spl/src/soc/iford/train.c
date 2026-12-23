/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ddr.h"
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"
#include "train.h"
#include "../../../xz/xz_config.h"

const uint16_t engines[] = { 0x1668, 0x1669, 0x166B, 0x166C };
const uint16_t engine_bus[] = { 0x1650, 0x1651, 0x1652, 0x1657 };

/* lock codes of the clock and the data delay lines: taps in one step of the coarse delay */
uint16_t clock_code, data_code;

static void engines_init(uint32_t size)
{
	uint32_t at = 0;
	unsigned int e;

	w16(REG(MAILBOX, 0x0B), 0xFFFF);
	for (e = 0; e < ENGINES; e++, at += size >> 12) {
		w16(BUS(e, 0x59), 0xE001);
		w16(BUS(e, 0x13), 3);
		w16(BUS(e, 0x43), 3);
		w16(ENGINE(e, 0x54), 0);
		w16(ENGINE(e, 0x55), 0);
		w16(ENGINE(e, 0x57), at);
		w16(ENGINE(e, 0x58), at >> 16);
		w16(ENGINE(e, 0x56), STEP_FILL);
		w16(ENGINE(e, 0x52), 0x28);
	}
}

static void engine_reset(unsigned int e)
{
	w16(BUS(e, 0x59), 0xE000);
	w16(BUS(e, 0x59), 0xE001);
	put(ENGINE(e, 0x59), 0x18, 0);
}

static void engine_start(unsigned int e, uint16_t pattern)
{
	put(ENGINE(e, 0x59), 0x18, 2);
	put(ENGINE(e, 0x59), 0x18, 3);
	put(ENGINE(e, 0x50), 0x0FFF, pattern);
	put(ENGINE(e, 0x50), 0x0FFF, pattern + 1);
}

/* the DQ bits that failed */
static uint32_t engine_result(unsigned int e)
{
	unsigned int n;

	for (n = 0; !(r16(ENGINE(e, 0x59)) & 4); n++) {
		if (n > ENGINE_TRIES)
			return ~0u;
		delay_ticks(STEP);
	}
	return r16(ENGINE(e, 0x65)) | (uint32_t)r16(ENGINE(e, 0x66)) << 16;
}

uint32_t test_one(uint16_t pattern)
{
	uint32_t bad;

	engine_reset(0);
	delay_ticks(STEP);
	engine_start(0, pattern);
	if (pattern & LOOP) {
		delay_ticks(TICKS_1MS);
		put(ENGINE(0, 0x50), 0x0FFF, pattern);
	}
	bad = engine_result(0);
	put(ENGINE(0, 0x50), 0x0FFF, pattern & ~LOOP);
	return bad;
}

static uint16_t lock_code(uint32_t reg)
{
	unsigned int i, n = 0, sum = 0, v;

	for (i = 0; i < CODE_TRIES; i++) {
		rmw16(CLOCK_CTRL, CLOCK_MEASURE, CLOCK_MEASURE);
		delay_ticks(STEP);
		v = r16(reg) & 0x3FF;
		rmw16(CLOCK_CTRL, CLOCK_MEASURE, 0);
		if (v >= CODE_LOW && v < CODE_HIGH) {
			sum += v;
			n++;
		}
	}
	v = n ? sum / n : CODE_DEFAULT;
	v += v & 1;
	return v < CODE_MAX ? v : CODE_MAX;
}

/* chip select and clock have two phases on LPDDR4X */
#define SELECTS		(CFG_DRAM == 5 ? 2 : 1)

/* phases that were set for one lock code, in the order they are changed */
static const struct {
	uint32_t base;
	uint8_t count;
} scaled[] = {
	{ PHASE(0x00), 36 }, { PHASE(0x12), 4 }, { PHASE(0x39), 4 }, { PHASE(0x4B), SELECTS },
	{ PHASE(0x3D), 28 }, { PHASE(0x4D), SELECTS },
};

#define SCALED		(36 + 4 + 4 + 28 + 2 * SELECTS)

static uint8_t rescale(uint8_t old, unsigned int from, unsigned int to)
{
	unsigned int v = (old & 0x7F) * to;

	if (to < from)
		v /= from;
	else if (v)
		v = (v + from - 1) / from - 1;
	return (old & 0x80) | (v < 0x7F ? v : 0x7F);
}

static void follow_lock_code(void)
{
	unsigned int from = r16(USED_CODE) & 0xFF, i, k, n;
	uint8_t old[SCALED];

	if (!from || !data_code || data_code > 0x7F)
		return;
	rmw16(PHASE_CTRL, 0, CTRL_AUTO);
	hold(1);
	for (i = n = 0; i < ARRAY_SIZE(scaled); i++)
		for (k = 0; k < scaled[i].count; k++, n++) {
			old[n] = get_byte(scaled[i].base, k);
			put_byte(scaled[i].base, k, rescale(old[n], from, data_code));
		}
	put(USED_CODE, 0xFF, data_code);
	hold(0);
	if (!test_one(PATTERN_FAST))
		return;
	for (i = n = 0; i < ARRAY_SIZE(scaled); i++)
		for (k = 0; k < scaled[i].count; k++, n++)
			put_byte(scaled[i].base, k, old[n]);
}

#if CFG_DRAM > 3

static int oe_dq[LANES], oe_dqs[LANES];
static uint8_t patterns_swapped;

static void enables_get(void)
{
	unsigned int i;

	for (i = 0; i < LANES; i++) {
		oe_dq[i] = get_nibble(PHASE(0x18), i) - get_nibble(PHASE(0x17), i);
		oe_dqs[i] = get_nibble(PHASE(0x19), i) - get_nibble(PHASE(0x16), i);
	}
}

unsigned int coarse_max(void)
{
	unsigned int burst = r16(REG(EMI, 0x01)) >> 8 & 3;

	return burst == 3 ? 15 : burst == 2 ? 7 : 0;
}

unsigned int limit(int v, unsigned int max)
{
	return v < 0 ? 0 : v < (int)max ? (unsigned int)v : max;
}

static uint32_t both_halves(uint32_t bad)
{
	bad = (bad | bad >> 16) & 0xFFFF;
	return bad | bad << 16;
}

/* all three engines, patterns 1, 2, 3 or 3, 1, 2 */
uint32_t test_all(void)
{
	static const uint16_t patterns[2][TESTERS] = {
		{ 0x0F02, 0x0F04, 0x0F06 }, { 0x0F06, 0x0F02, 0x0F04 },
	};
	const uint16_t *p = patterns[patterns_swapped];
	uint32_t bad = 0;
	unsigned int e;

	patterns_swapped ^= 1;
	for (e = 0; e < TESTERS; e++)
		engine_reset(e);
	delay_ticks(STEP);
	for (e = 0; e < TESTERS; e++)
		engine_start(e, p[e]);
	for (e = 0; e < TESTERS; e++)
		bad |= engine_result(e);
	for (e = 0; e < TESTERS; e++)
		put(ENGINE(e, 0x50), 0x0FFF, p[e]);
	return both_halves(bad);
}

uint32_t test_long(void)
{
	uint32_t bad = 0;
	unsigned int e;

	for (e = 0; e < 2; e++)
		engine_reset(e);
	delay_ticks(STEP);
	for (e = 0; e < 2; e++)
		engine_start(e, PATTERN_LOOP);
	delay_ticks(TICKS_1MS);
	for (e = 0; e < 2; e++) {
		put(ENGINE(e, 0x50), 0x0FFF, PATTERN_LOOP);
		bad |= engine_result(e);
	}
	for (e = 0; e < 2; e++)
		put(ENGINE(e, 0x50), 0x0FFF, PATTERN_LOOP & ~LOOP);
	return both_halves(bad);
}

/* one coarse step more for the write data of a slot: bits in a row but for two gaps */
static unsigned int late_bit(unsigned int slot)
{
	return slot + (slot < 18 ? 15 : slot < 34 ? 18 : 20);
}

uint16_t get_late(unsigned int slot)
{
	unsigned int bit = late_bit(slot);

	return r16(COARSE(1 + bit / 16)) >> bit % 16 & 1;
}

void put_late(unsigned int slot, int on)
{
	unsigned int bit = late_bit(slot);

	put(COARSE(1 + bit / 16), 1u << bit % 16, on);
}

void put_nibble(uint32_t reg, unsigned int lane, uint16_t v)
{
	put(reg, 0xF << 4 * lane, v);
}

uint16_t get_nibble(uint32_t reg, unsigned int lane)
{
	return get(reg, 0xF << 4 * lane);
}

/* the output enable keeps its distance */
void put_coarse_dq(unsigned int lane, unsigned int v)
{
	v = limit(v, coarse_max());
	put_nibble(PHASE(0x17), lane, v);
	put_nibble(PHASE(0x18), lane, limit((int)v + oe_dq[lane], coarse_max()));
}

void put_coarse_dqs(unsigned int lane, unsigned int v)
{
	v = limit(v, coarse_max());
	put_nibble(PHASE(0x16), lane, v);
	put_nibble(PHASE(0x19), lane, limit((int)v + oe_dqs[lane], coarse_max()));
}

int phase_taps(uint16_t phase)
{
	return phase < PHASE_HALF ? phase : phase - PHASE_HALF + data_code / 2;
}

uint16_t taps_phase(unsigned int taps)
{
	return taps < data_code / 2u ? taps : taps - data_code / 2 + PHASE_HALF;
}

void phase_move(uint16_t *coarse, uint16_t *phase, int by)
{
	int v = phase_taps(*phase) + by;

	for (; v < 0; v += data_code)
		--*coarse;
	for (; by > 0 && v >= data_code; v -= data_code)
		++*coarse;
	*phase = taps_phase(v);
}

void phases_get(struct phases *p)
{
	unsigned int i;

	for (i = 0; i < SLOTS; i++)
		p->fine[i] = get_byte(WR_PHASE, i);
	for (i = 0; i < SLOTS; i++)
		p->late[i] = get_late(i);
	for (i = 0; i < LANES; i++)
		p->coarse[i] = get_nibble(PHASE(0x17), i);
	for (i = 0; i < LANES; i++)
		p->coarse_oe[i] = get_nibble(PHASE(0x18), i);
}

/* both halves are wired alike: training starts from the lower one */
void same_halves(uint16_t *v)
{
	memcpy(v + SIDE, v, SIDE * sizeof(*v));
}

void phases_put(const struct phases *p)
{
	unsigned int i;

	for (i = 0; i < SLOTS; i++)
		put_byte(WR_PHASE, i, p->fine[i]);
	for (i = 0; i < SLOTS; i++)
		put_late(i, p->late[i]);
	for (i = 0; i < LANES; i++)
		put_nibble(PHASE(0x17), i, p->coarse[i]);
	for (i = 0; i < LANES; i++)
		put_nibble(PHASE(0x18), i, p->coarse_oe[i]);
}

/* the slots of a lane: its data bits, or the mask that moves with them */
unsigned int lane_slot(unsigned int lane, unsigned int i)
{
	return i < 8 ? DQ(lane * 8 + i) : DM(lane);
}

static void edge_note(struct edge *best, struct edge *now, int bad, int was_bad,
		      unsigned int n, unsigned int step)
{
	if (!was_bad) {
		now->end = bad ? n : n + step;
	} else if (!bad) {
		now->start = n;
		now->end = n + step;
	}
	if (!now->start)
		best->first = now->end;
	if (now->end - now->start > best->end - best->start) {
		best->start = now->start;
		best->end = now->end;
	}
}

/*
 * Lanes share a coarse delay with their mask: when it goes back for one of them,
 * the other is made late instead.
 */
static int make_late(const struct phases *was, uint16_t *late, unsigned int slot)
{
	unsigned int phase = data_code / 2 + PHASE_HALF + was->fine[slot];

	if (!late[slot]) {
		late[slot] = 1;
		put_late(slot, 1);
		return 0;
	}
	if (phase > PHASE_LIMIT)
		return -1;
	put_byte(WR_PHASE, slot, phase);
	return 0;
}

/* moves the data bits or the masks through one coarse step */
static void write_sweep(const struct phases *was, struct edge *best, int by, int mask)
{
	struct edge now[SLOTS] = { 0 };
	uint16_t late[SLOTS], phase[LANES], lane_late[LANES], coarse[LANES];
	unsigned int n, i, lane, slot, step = by < 0 ? -by : by;
	uint32_t bad, before = ~0u;

	memset(best, 0, SLOTS * sizeof(*best));
	memcpy(late, was->late, sizeof(late));
	memcpy(coarse, was->coarse, sizeof(coarse));
	for (lane = 0; lane < LANES; lane++) {
		slot = lane_slot(lane, mask ? 8 : 0);
		phase[lane] = was->fine[slot];
		lane_late[lane] = was->late[slot];
	}
	for (n = 0; n < data_code; n += step) {
		for (lane = 0; n && lane < LANES; lane++) {
			uint16_t c = coarse[lane];

			phase_move(&c, &phase[lane], by);
			if (c == coarse[lane])
				continue;
			if (by > 0) {
				if (lane_late[lane]) {
					phase[lane] += PHASE_HALF + data_code / 2;
					if (phase[lane] > PHASE_LIMIT)
						return;
				}
				lane_late[lane] = 1;
				c--;
			} else if (lane_late[lane]) {
				lane_late[lane] = 0;
				c++;
			} else {
				hold(1);
				for (i = mask ? 0 : 8; i < (mask ? 8 : 9); i++)
					if (make_late(was, late, lane_slot(lane, i)))
						return;
				hold(0);
				delay_ticks(STEP);
			}
			coarse[lane] = c;
		}
		hold(1);
		for (i = 0; i < (mask ? LANES : 32); i++) {
			lane = mask ? i : i / 8;
			slot = mask ? DM(i) : DQ(i);
			put_byte(WR_PHASE, slot, phase[lane]);
			if (late[slot] != lane_late[lane]) {
				late[slot] = lane_late[lane];
				put_late(slot, late[slot]);
			}
		}
		for (lane = 0; lane < LANES; lane++)
			put_coarse_dq(lane, coarse[lane]);
		hold(0);
		delay_ticks(STEP);
		bad = test_all();
		for (i = 0; i < (mask ? LANES : 32); i++) {
			uint32_t which = mask ? 0xFFu << 8 * i : 1u << i;

			slot = mask ? DM(i) : DQ(i);
			edge_note(&best[slot], &now[slot], (bad & which) != 0,
				  (before & which) != 0, n, step);
		}
		if (bad == ~0u)
			return;
		before = bad;
	}
}

/* the same place written with the smallest phase, or with the late bit */
static void phases_tidy(void)
{
	unsigned int slot, half = data_code / 2;

	for (slot = 0; slot < SLOTS; slot++) {
		uint16_t phase = get_byte(WR_PHASE, slot), late = get_late(slot), to;
		unsigned int taps = phase & 0x7F, on = late;

		if (taps < half)
			continue;
		if (phase < PHASE_HALF) {
			if (late ? taps >= data_code : taps >= 2u * data_code)
				return;
			if (late || taps < data_code) {
				to = PHASE_HALF - half + taps;
			} else {
				on = 1;
				to = taps - data_code;
				if (taps >= data_code + half)
					to += PHASE_HALF - half;
			}
		} else {
			if (late || taps >= data_code + half)
				return;
			on = 1;
			to = taps < data_code ? taps - half : (unsigned int)phase - data_code;
		}
		if (to != phase)
			put_byte(WR_PHASE, slot, to);
		if (on != late)
			put_late(slot, on);
	}
}

static int less(int v, int by)
{
	return v ? v - by : 0;
}

/* the widest of the three windows a slot can have */
static void window_pick(const struct edge *up, const struct edge *down, unsigned int step,
			int *from, int *to)
{
	int up_end = less(up->end, step), up_first = less(up->first, step);
	int down_end = less(down->end, step), down_first = less(down->first, step);
	int middle = up_first + down_first, later = up_end - up->start;
	int earlier = down_end - down->start;

	*from = -down_first;
	*to = up_first;
	if (middle < later && later >= earlier) {
		*from = up->start;
		*to = up_end;
	} else if ((middle < later ? later : middle) < earlier) {
		*from = -down_end;
		*to = -down->start;
	}
}

/* 0, or -1 if the middle cannot be set */
static int write_centre(const struct phases *was, const int *from, const int *to)
{
	unsigned int k = data_code, lane, i, slot;
	uint16_t taps[SLOTS] = { 0 }, coarse[LANES] = { 0 };
	int bad = 0;

	for (lane = 0; lane < LANES && !bad; lane++) {
		unsigned int least = 0xFFFF;

		for (i = 0; i < 9; i++) {
			unsigned int first = lane_slot(lane, i & 8);
			int v;

			slot = lane_slot(lane, i);
			v = k * (was->coarse[lane] + was->late[first]) +
			    phase_taps(was->fine[first]) + (from[slot] + to[slot]) / 2;
			if (v < 0) {
				bad = 1;
				break;
			}
			taps[slot] = v;
			if (taps[slot] < least)
				least = taps[slot];
		}
		coarse[lane] = least / k;
	}
	if (bad)
		return -1;
	hold(1);
	for (lane = 0; lane < LANES; lane++) {
		for (i = 0; i < 9; i++) {
			unsigned int v;

			slot = lane_slot(lane, i);
			v = taps[slot] - k * coarse[lane];
			if (v >= 2 * k)
				return -1;
			put_byte(WR_PHASE, slot, taps_phase(v < k ? v : v - k));
			put_late(slot, v >= k);
		}
		put_coarse_dq(lane, coarse[lane]);
	}
	hold(0);
	delay_ticks(STEP);
	return test_all() ? -1 : 0;
}

/* finds the write windows, and puts the phases in their middle unless only asked for them */
void write_train(uint16_t *least, uint16_t *sum, int only_look)
{
	struct edge up[SLOTS], down[SLOTS], up_dm[SLOTS], down_dm[SLOTS];
	unsigned int slot, i, lane, step = only_look ? WR_STEP_VREF : WR_STEP;
	int from[SLOTS], to[SLOTS], blind = 0;
	struct phases was;

	rmw16(PHASE_CTRL, 0, CTRL_AUTO);
	phases_tidy();
	phases_get(&was);
	same_halves(was.fine);
	same_halves(was.late);
	write_sweep(&was, up, step, 0);
	phases_put(&was);
	write_sweep(&was, down, -(int)step, 0);
	phases_put(&was);
	if (!only_look) {
		write_sweep(&was, up_dm, step, 1);
		phases_put(&was);
		write_sweep(&was, down_dm, -(int)step, 1);
		phases_put(&was);
		for (lane = 0; lane < LANES; lane++) {
			up[DM(lane)] = up_dm[DM(lane)];
			down[DM(lane)] = down_dm[DM(lane)];
		}
	}
	*least = 0xFFFF;
	*sum = 0;
	for (slot = 0; slot < SLOTS; slot++)
		window_pick(&up[slot], &down[slot], step, &from[slot], &to[slot]);
	for (i = 0; i < 32; i++) {
		uint16_t width = 0;

		slot = DQ(i);
		if (up[slot].end || down[slot].end)
			width = to[slot] - from[slot];
		else
			blind = 1;
		if (width < *least)
			*least = width;
		*sum += width;
	}
	if (!*sum)
		*least = 0;
	if (only_look)
		return;
	for (lane = 0; lane < LANES; lane++)
		if (!up[DM(lane)].end && !down[DM(lane)].end)
			blind = 1;
	if (!write_centre(&was, from, to) && !blind)
		return;
	print("write training failed\r\n");
	phases_put(&was);
	hold(0);
}

static int gate_get(unsigned int lane)
{
	int v = get_byte(RD_GATE, lane);

	return v & 0x80 ? -(v & 0x7F) : v & 0x7F;
}

static void gate_put(unsigned int lane, int v)
{
	put_byte(RD_GATE, lane, v < 0 ? 0x80 + limit(-v, 0x7F) : limit(v, 0x7F));
}

static void read_put(const struct read_eye *r)
{
	unsigned int i;

	for (i = 0; i < LANES; i++)
		put(RD_DQS(i), 0x1FF, r->dqs[i]);
	for (i = 0; i < SLOTS; i++)
		put_byte(RD_PHASE, i, r->dq[i]);
	for (i = 0; i < LANES; i++)
		gate_put(i, r->gate[i]);
}

static int dqs_shift(const struct read_eye *r, int by)
{
	unsigned int i;
	int bad = 0;

	for (i = 0; by && i < LANES; i++) {
		int v = r->dqs[i] + by;

		if (v > RD_DQS_MAX)
			return -1;
		if (v < 0)
			bad = -1;
		else
			put(RD_DQS(i), 0x1FF, v);
	}
	return bad;
}

static int dq_shift(const struct read_eye *r, int by)
{
	unsigned int i;
	int bad = 0;

	for (i = 0; i < 32; i++) {
		int v = r->dq[DQ(i)] + by;

		if (v < 0)
			bad = -1;
		else
			put_byte(RD_PHASE, DQ(i), limit(v, RD_PHASE_MAX));
	}
	return bad;
}

static void dm_shift(const struct read_eye *r, int by)
{
	unsigned int i;

	for (i = 0; i < LANES; i++)
		put_byte(RD_PHASE, DM(i), limit(r->dq[DM(i)] + by, RD_PHASE_MAX));
}

/*
 * The strobe moves away from the bits under test, or they move from it as far as they
 * can and the strobe the rest of the way. The others keep their distance to the strobe.
 */
static void read_sweep(struct read_eye *r, int strobe, int mask)
{
	uint16_t *edge = strobe ? r->right : r->left;
	unsigned int i, n, most = 0;
	uint32_t failed = 0;
	int bad, room;

	for (i = 0; i < SLOTS; i++)
		if (r->dq[i] > most)
			most = r->dq[i];
	room = RD_PHASE_MAX - most;
	for (n = 0; n <= clock_code; n += r->step) {
		int over = (int)n - room;

		put(PHY(0x38), 0x0800, 0);
		if (strobe) {
			bad = dqs_shift(r, n);
			if (mask && n)
				dq_shift(r, n);
			else if (n)
				dm_shift(r, n);
		} else if (over <= 0) {
			bad = 0;
			if (!mask && n)
				dq_shift(r, n);
			if (n)
				dm_shift(r, n);
		} else {
			bad = dqs_shift(r, -over);
			dm_shift(r, room);
			bad |= dq_shift(r, mask ? -over : room);
		}
		put(PHY(0x38), 0x0800, 1);
		if (bad)
			return;
		failed |= test_all();
		for (i = 0; i < (mask ? LANES : 32); i++)
			if (!(failed & (mask ? 0xFFu << 8 * i : 1u << i)))
				edge[mask ? DM(i) : DQ(i)] = n + r->step;
		if (failed == ~0u)
			return;
	}
}

static void read_centre(const struct read_eye *r)
{
	int gate[LANES], phase[SLOTS], least;
	unsigned int slot, lane, i;

	for (slot = 0; slot < SLOTS; slot++)
		phase[slot] = r->dq[slot] - (r->right[slot] - r->left[slot]) / 2;
	for (lane = 0; lane < LANES; lane++) {
		gate[lane] = r->gate[lane];
		least = 0;
		for (i = 0; i < 9; i++)
			if (phase[lane_slot(lane, i)] < least)
				least = phase[lane_slot(lane, i)];
		gate[lane] += least;
		if (gate[lane] < RD_GATE_MIN - clock_code / 2) {
			gate[lane] += 2;
			least -= 2;
		}
		for (i = 0; i < 9; i++)
			phase[lane_slot(lane, i)] -= least;
	}
	for (lane = 0; lane < LANES; lane++)
		gate_put(lane, gate[lane]);
	for (slot = 0; slot < SLOTS; slot++)
		put_byte(RD_PHASE, slot, limit(phase[slot], RD_PHASE_MAX));
}

/* finds the read windows, and puts the strobes in their middle unless only asked for them */
void read_train(struct margin *m, int only_look)
{
	struct read_eye r = { .step = RD_STEP };
	unsigned int i, blind = 0;

	rmw16(PHASE_CTRL, 0, CTRL_AUTO);
	put(PHY(0x48), 1, 0);
	for (i = 0; i < LANES; i++) {
		unsigned int v = gate_get(i) + clock_code / 2;

		if (v <= RD_DQS_MAX)
			put(RD_DQS(i), 0x1FF, v);
	}
	for (i = 0; i < LANES; i++)
		r.dqs[i] = get(RD_DQS(i), 0x1FF);
	for (i = 0; i < SLOTS; i++)
		r.dq[i] = get_byte(RD_PHASE, i);
	for (i = 0; i < LANES; i++)
		r.gate[i] = gate_get(i);
	same_halves(r.dq);
	for (i = 0; i < 4; i++) {
		if (only_look && i & 1)
			continue;
		read_sweep(&r, i < 2, i & 1);
		read_put(&r);
	}
	for (i = 0; i < SLOTS; i++) {
		r.left[i] = less(r.left[i], r.step);
		r.right[i] = less(r.right[i], r.step);
	}
	if (!only_look) {
		read_centre(&r);
		for (i = 0; i < 32; i++)
			if (!r.left[DQ(i)] && !r.right[DQ(i)])
				blind = 1;
		if (blind)
			read_put(&r);
	}
	for (i = 0; i < 32; i++) {
		uint16_t width = r.left[DQ(i)] + r.right[DQ(i)];

		if (!(i % 16)) {
			m->least[i / 16] = 0xFFFF;
			m->sum[i / 16] = 0;
		}
		if (width < m->least[i / 16])
			m->least[i / 16] = width;
		m->sum[i / 16] += width;
	}
	put(PHY(0x48), 1, 1);
}

/* moves all write data by the same number of taps */
void write_shift(int by)
{
	unsigned int lane, i, slot, k = data_code;
	unsigned int least[LANES], c;
	struct phases was;
	uint16_t late_now[SLOTS];
	int taps[SLOTS];

	phases_get(&was);
	memcpy(late_now, was.late, sizeof(late_now));
	same_halves(was.fine);
	same_halves(was.late);
	for (lane = 0; lane < LANES; lane++) {
		least[lane] = 0xFFFF;
		for (i = 0; i < 9; i++) {
			slot = lane_slot(lane, i);
			taps[slot] = phase_taps(was.fine[slot]) + by +
				     k * (was.late[slot] + was.coarse[lane]);
			if (taps[slot] < 0)
				return;
			if ((unsigned int)taps[slot] < least[lane])
				least[lane] = taps[slot];
		}
	}
	for (lane = 0; lane < LANES; lane++) {
		c = least[lane] / k;
		if (coarse_max() && c > coarse_max())
			return;
		for (i = 0; i < 9; i++) {
			unsigned int v, late;

			slot = lane_slot(lane, i);
			v = taps[slot] - k * c;
			late = v >= k;
			if (late != late_now[slot])
				put_late(slot, late);
			put_byte(WR_PHASE, slot, taps_phase(late ? v - k : v));
		}
		put_coarse_dq(lane, c);
	}
}

/* is the strobe in the middle of the write data? returns 0 if that needs no training */
int strobe_level(void)
{
	uint16_t phase[LANES], coarse[LANES];
	unsigned int lane, i;
	int fifth = data_code / 5, tenth = data_code / 10, bad = 0;

	for (lane = 0; lane < LANES; lane++) {
		phase[lane] = get_byte(WR_DQS, lane);
		coarse[lane] = get_nibble(PHASE(0x16), lane);
	}
	for (i = 0; i < 3; i++) {
		hold(1);
		for (lane = 0; lane < LANES; lane++) {
			uint16_t p = phase[lane], c = coarse[lane];

			phase_move(&c, &p, ((int)i - 1) * fifth);
			put_byte(WR_DQS, lane, p);
			put_coarse_dqs(lane, c);
		}
		hold(0);
		delay_ticks(STEP);
		if (test_long())
			bad |= 1 << i;
	}
	if (bad == 6)
		write_shift(fifth);
	else if (bad == 3)
		write_shift(-fifth);
	else if (bad == 4)
		write_shift(tenth);
	else if (bad == 1)
		write_shift(-tenth);
	for (lane = 0; lane < LANES; lane++) {
		put_byte(WR_DQS, lane, phase[lane]);
		put_coarse_dqs(lane, coarse[lane]);
	}
	return bad && bad != 4 && bad != 1;
}

/* the first of two fields in a half */
#define VREF_LOW	(CFG_DRAM == 5 ? 0x7F : 0x7F00)

struct vref_search {
	int least[2], sum[2], at[2];
	uint16_t best[2];
};

static void read_vref_put(const uint16_t *v)
{
	unsigned int half;

	hold(1);
	for (half = 0; half < 2; half++) {
		put(COARSE(0x66 + half), !half ? VREF_LOW : 0x7F00, v[half]);
		put(COARSE(0x66 + half), 0x7F00, v[half]);
	}
	hold(0);
	delay_ticks(STEP);
}

static void read_vref_try(struct vref_search *s, const uint16_t *base, const int *by,
			  const int *at)
{
	struct margin m;
	uint16_t v[2];
	unsigned int half;

	for (half = 0; half < 2; half++)
		v[half] = limit(base[half] + by[half], VREF_MAX);
	read_vref_put(v);
	read_train(&m, 1);
	for (half = 0; half < 2; half++)
		if (m.least[half] > s->least[half] ||
		    (m.least[half] == s->least[half] && m.sum[half] > s->sum[half])) {
			s->least[half] = m.least[half];
			s->sum[half] = m.sum[half];
			s->at[half] = at[half];
			s->best[half] = v[half];
		}
}

/* one step up, one down, then on in the better direction */
static void read_vref_climb(struct vref_search *s, int step)
{
	uint16_t base[2] = { s->best[0], s->best[1] };
	int way[2] = { 1, 1 }, by[2], at[2], n;
	unsigned int half;

	s->at[0] = s->at[1] = 0;
	for (n = 1;; n++) {
		if (n == 2) {
			for (half = 0; half < 2; half++) {
				way[half] = -1;
				by[half] = -step;
				at[half] = -1;
			}
			read_vref_try(s, base, by, at);
			for (half = 0; half < 2; half++)
				way[half] = s->at[half] == 1 ? 1 : -1;
		}
		for (half = 0; half < 2; half++) {
			by[half] = n * step * way[half];
			at[half] = n * way[half];
		}
		read_vref_try(s, base, by, at);
		if (n > 1 && s->at[0] != at[0] && s->at[1] != at[1])
			return;
	}
}

void read_vref_train(void)
{
	static const int none[2];
	struct vref_search s = { .least = { -1, -1 }, .sum = { -1, -1 }, .at = { -1, -1 } };
	uint16_t base[2];

	base[0] = get(COARSE(0x66), VREF_LOW);
	base[1] = get(COARSE(0x67), 0x7F00);
	rmw16(PHASE_CTRL, 0, CTRL_AUTO);
	s.best[0] = base[0];
	s.best[1] = base[1];
	read_vref_try(&s, base, none, none);
	read_vref_climb(&s, 4);
	read_vref_climb(&s, 2);
	read_vref_put(s.best);
}

int thin(const struct margin *m)
{
	return m->least[0] < clock_code / 2 || m->least[1] < clock_code / 2;
}

/*
 * The DRAM's own reference for write data (or commands): two ranges that overlap,
 * the one with bit 6 is the lower one on DDR4 and the upper one on LPDDR4X.
 */
#define RANGE_2		0x40
#define RANGE_DIFF	(CFG_DRAM == 4 ? -0x17 : 0x1E)
#define LEVEL_MAX	0x32

uint16_t vref_move(uint16_t v, int by)
{
	uint16_t range = v & RANGE_2;
	int level = (v & 0x3F) + by, up = RANGE_DIFF > 0, lower = !range;

	if (level < 0 && lower != up) {
		level += up ? RANGE_DIFF : -RANGE_DIFF;
		range ^= RANGE_2;
	} else if (level > LEVEL_MAX && lower == up) {
		level -= up ? RANGE_DIFF : -RANGE_DIFF;
		range ^= RANGE_2;
	}
	return (v & 0xFF80) | range | (limit(level, LEVEL_MAX) & 0x3F);
}

uint16_t vref_try(struct vref_climb *s, uint16_t v, int by, int at)
{
	uint16_t least, sum;

	v = vref_move(v, by);
	s->set(v);
	s->look(&least, &sum);
	if (least > s->least || (least == s->least && sum > s->sum)) {
		s->least = least;
		s->sum = sum;
		s->at = at;
		s->best = v;
	}
	return v;
}

void vref_climb(struct vref_climb *s, uint16_t v, int step)
{
	int way, n = 1;

	s->at = 0;
	vref_try(s, v, step, 1);
	v = s->best;
	way = s->at == 1 ? 1 : -1;
	if (s->at != 1)
		n = 0;
	do
		v = vref_try(s, v, way * step, ++n);
	while (s->at == n);
}

void write_look(uint16_t *least, uint16_t *sum)
{
	write_train(least, sum, 1);
}

#endif

#if CFG_DRAM == 4

#define MR6_TRAINING	0x80

/* a mask outside the range of its data bits is moved to the nearest of them */
static void masks_pull_in(void)
{
	unsigned int lane, i, slot, low[LANES], high[LANES], at[9];

	for (lane = 0; lane < LANES; lane++) {
		low[lane] = high[lane] = 0;
		for (i = 0; i < 9; i++) {
			slot = lane_slot(lane, i);
			at[i] = data_code * get_late(slot) + phase_taps(get_byte(WR_PHASE, slot));
			if (i < 8 && at[i] < at[low[lane]])
				low[lane] = i;
			if (i < 8 && at[i] > at[high[lane]])
				high[lane] = i;
		}
		if (at[8] > at[high[lane]])
			i = high[lane];
		else if (at[8] < at[low[lane]])
			i = low[lane];
		else
			continue;
		slot = lane_slot(lane, i);
		put_byte(WR_PHASE, DM(lane), get_byte(WR_PHASE, slot));
		put_late(DM(lane), get_late(slot));
	}
}

static void mr6_write(uint16_t v)
{
	unsigned int n;

	w16(REG(DDR_CTL, 0x11), 0xD000 | (v & 0xFF));
	w16(REG(DDR_CTL, 0x10), 0x8010);
	for (n = 0; n < 1002 && !(r8(REG(DDR_CTL, 0x15)) & 1); n++)
		delay_ticks(STEP);
	w16(REG(DDR_CTL, 0x10), 0x8100);
	w16(REG(DDR_CTL, 0x10), 0x8000);
}

static void mr6_train(void)
{
	struct vref_climb s = { .set = mr6_write, .look = write_look,
				.least = -1, .sum = -1, .at = -1 };
	uint16_t v = vref_move(get(VREF_DRAM, 0xFF) | MR6_TRAINING, 0);

	mr6_write(v);
	v = vref_try(&s, v, 0, 0);
	vref_climb(&s, v, 4);
	vref_climb(&s, s.best, 2);
	mr6_write(s.best);
	put(VREF_DRAM, 0xFF, s.best);
	mr6_write(vref_move(s.best & ~MR6_TRAINING, 0));
}

static int train(void)
{
	uint16_t least, sum;
	struct margin m;

	if (strobe_level()) {
		write_train(&least, &sum, 0);
		if (test_long()) {
			read_train(&m, 0);
			if (test_long()) {
				write_train(&least, &sum, 0);
				if (test_long())
					return -1;
			}
		}
	}
	read_vref_train();
	read_train(&m, 0);
	if (thin(&m)) {
		masks_pull_in();
		read_train(&m, 0);
		if (thin(&m))
			print("read window is thin\r\n");
	}
	if (test_one(PATTERN_LOOP))
		return -1;
	mr6_train();
	write_train(&least, &sum, 0);
	if (least < data_code / 2) {
		write_train(&least, &sum, 0);
		if (least < data_code / 2)
			print("write window is thin\r\n");
	}
	return test_long() ? -1 : 0;
}

#endif

int ddr_train(uint32_t size)
{
#if CFG_DRAM == 5
	uint16_t was = r16(TRAINING) & TRAINING_ON;
	int bad;
#endif

	engines_init(size);
	put(PHY(0x1F), 0x8000, 1);
#if CFG_DRAM == 5
	rmw16(TRAINING, 0, TRAINING_ON);
#endif
	clock_code = lock_code(CLOCK_CODE);
	data_code = lock_code(DATA_CODE);
	follow_lock_code();
#if CFG_DRAM > 3
	enables_get();
#endif
#if CFG_DRAM == 5
	bad = lp4_train();
	if (!bad)
		rmw16(TRAINING, TRAINING_ON, was);
	return bad;
#elif CFG_DRAM == 4
	return train();
#else
	return 0;
#endif
}

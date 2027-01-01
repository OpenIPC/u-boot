// SPDX-License-Identifier: GPL-2.0+
typedef unsigned int u32;

extern volatile u32 *paced(u32 addr);

#define REG(o)		(*paced(0x40000000 + (o)))

#define STATUS		REG(0x004)
#define R_PATTERN	REG(0x008)
#define R_CA_WINDOW	REG(0x00c)
#define R_RX_WINDOW	REG(0x010)
#define R_TX_WINDOW	REG(0x014)
#define PHY_ID		REG(0x100)
#define PHY_POWER	REG(0x104)
#define PHY_MODE	REG(0x108)
#define CK_PHASE	REG(0x10c)
#define CK_TAP		REG(0x110)
#define CK_OUT		REG(0x114)
#define DRV_PULLUP_REG	0x118
#define DRV_PULLUP	REG(DRV_PULLUP_REG)
#define CA_PHASE_REG	0x11c
#define CA_PHASE	REG(CA_PHASE_REG)
#define CA_TAP_REG	0x120
#define CA_TAP		REG(CA_TAP_REG)
#define DRV_CA_REG	0x124
#define DRV_CA		REG(DRV_CA_REG)
#define PHASE_REG(n)	(0x128 + 4 * (n))
#define PHASE(n)	REG(PHASE_REG(n))
#define TAP_REG(lane)	(0x138 + 8 * (lane))
#define TAP(lane)	REG(TAP_REG(lane))
#define RX_TAP(lane)	REG(0x13c + 8 * (lane))
#define MCU_MODE	REG(0x150)
#define DRV_DQ0_REG	0x158
#define DRV_DQ0		REG(DRV_DQ0_REG)
#define RX_CFG0_REG	0x15c
#define RX_CFG0		REG(RX_CFG0_REG)
#define RX_CFG1_REG	0x164
#define RX_CFG1		REG(RX_CFG1_REG)
#define WRLVL_SAMPLE	REG(0x168)
#define SAMPLE		REG(0x16c)
#define PLL		REG(0x170)
#define TAP_TRIM	REG(0x174)
#define ZQ_REG		0x178
#define ZQ		REG(ZQ_REG)
#define BIAS		REG(0x17c)
#define DFI_OWNER	REG(0x400)
#define DRAM_CMD	REG(0x404)
#define DRAM_CTRL	REG(0x40c)
#define DRAM_RESET	REG(0x418)
#define DRAM_MR		REG(0x420)
#define DRAM_TIMING1	REG(0x424)
#define DRAM_TIMING2	REG(0x428)
#define DRAM_TIMING3	REG(0x42c)
#define DRAM_434	REG(0x434)
#define DRAM_438	REG(0x438)
#define RX_COMPARE(n)	REG(0x440 + 4 * (n))
#define RX_PATTERN	REG(0x454)
#define DRAM_TIMING4	REG(0x45c)
#define BIST_CMD	REG(0x500)
#define BIST_LEN	REG(0x504)
#define BIST_STATUS	REG(0x508)
#define BIST_DATA	REG(0x50c)
#define CLK_ALIGN	REG(0x510)
#define DBG_UART(o)	(*paced(0x30000000 + (o)))

#define PHASE_CALIBRATE	2
#define PHASE_CA	4
#define PHASE_DRAM	5
#define PHASE_READ	6
#define PHASE_WRITE	9
#define PHASE_PATTERN	11
#define PHASE_CA_SWEEP	12
#define PHASE_VERIFY	13
#define PHASE_DONE	14

#define VERSION		0x01
#define MHZ		1866

/* DDR3-1866, CL 13, CWL 9; what the DRAM and the sequencer are given */
#define MR0		0x0f14
#define MR1		0x4004
#define MR2		0x8020
#define MR3		0xc000
#define MR1_WRLVL	0x80
#define MR3_MPR		0x4
#define BA_LATCH	0x10000
#define CTRL		0x1e000000
#define TIMING1		0x060c200a
#define TIMING2		0x79037766
#define TIMING3		0x2e4f8e11
#define TIMING4		0x000d0000
#define TIMING_438	0x00070000

#define CTRL_RESET	0x8
#define CTRL_MANUAL	0x100
#define CTRL_MPR_READ	0x2110
#define CTRL_MPR	0x2100
#define CTRL_WRLVL	0x12100

#define PHASES		8
#define CA_GROUPS	5

enum { SEARCH, IN, INSIDE, DONE = 8 };

/* A delay: in quarters of a clock, and in taps */
struct pos {
	u32 phase;
	u32 tap;
};

extern void delay(u32 n);
extern u32 udiv(u32 n, u32 d);

static const unsigned char phase_code[PHASES] = {
	0x00, 0x0b, 0x14, 0x1f, 0x20, 0x2b, 0x34, 0x3f
};

static struct pos ck;
static struct pos ca_offset[CA_GROUPS];
static u32 dq_phase;
static u32 taps;		/* in a quarter of a clock */
static u32 tap_len;		/* quarters of a picosecond */

static void field(u32 reg, u32 shift, u32 width, u32 val)
{
	u32 mask = ((1u << width) - 1) << shift;
	u32 old = REG(reg);

	REG(reg) = (old & ~mask) | ((val << shift) & mask);
}

static u32 code(u32 phase)
{
	return phase_code[phase % PHASES];
}

static void status(u32 phase)
{
	STATUS = phase << 28 | MHZ << 8 | VERSION;
}

static void mode_register(u32 val)
{
	DRAM_MR = val;
	DRAM_CMD = 1;
}

/* Zero if what was written comes back */
static u32 bist(u32 cmd, u32 len)
{
	BIST_CMD = cmd;
	BIST_LEN = (len > 1 ? 1 << 17 : 0) | 1 << 16 | len;
	while (BIST_STATUS & 7)
		;
	return BIST_STATUS >> 16;
}

static struct pos middle(struct pos a, struct pos b)
{
	u32 sum = ((a.phase + b.phase) * taps + a.tap + b.tap) >> 1;
	struct pos m;

	m.phase = udiv(sum, taps);
	m.tap = sum - m.phase * taps;
	return m;
}

static u32 distance(struct pos a, struct pos b)
{
	return (b.phase - a.phase) * taps + b.tap - a.tap;
}

static void setup(void)
{
	PHY_ID = 0x800000b4;
	ZQ = 0x20000;
	BIAS = 0xa5294000;
	TAP_TRIM = 0x001db6db;
	PLL = 0x1917e279;
	PLL = 0x1917a279;
	DRV_PULLUP = 0x005b7632;
	DRV_CA = 0x00005144;
	DRV_DQ0 = 0x00038544;
	RX_CFG0 = 0x001b9144;
	DRAM_438 = TIMING_438;
	DRAM_434 = 0x401;
	PHY_POWER = 0xff;
	PHY_POWER = 0x007800ff;
	PHY_POWER = 0x01f800ff;
	PHY_POWER = 0x01fffcff;
	PHY_POWER = 0x09ffffff;
	DRAM_438 = TIMING_438;
	DRAM_434 = 0x401;
}

/* Length of a tap: where the sampler flips between neighbouring phases */
static void measure_taps(void)
{
	u32 sum = 0, done = 0, t, i, k, a, b;

	PHY_MODE = PHY_MODE | 0x10;
	for (i = 0; i < 16; i += 4) {
		a = phase_code[i / 4] << 6 | phase_code[i / 4] << 12;
		b = phase_code[i / 4 + 1] << 6 | phase_code[i / 4 + 1] << 12;

		PHASE(0) = b;
		PHASE(2) = b;
		PHASE(1) = a;
		PHASE(3) = a;
		TAP(0) = 0;
		for (t = 8; t < 63 && (done >> i & 3) != 3; t++) {
			TAP(1) = t << 8 | t;
			for (k = 0; k < 2; k++)
				if (!(SAMPLE & 0x200 << 2 * k) &&
				    !(done & 1 << (i + k))) {
					sum += t;
					done |= 1 << (i + k);
				}
		}

		PHASE(0) = a;
		PHASE(2) = a;
		PHASE(1) = b;
		PHASE(3) = b;
		TAP(1) = 0;
		for (t = 8; t < 63 && (done >> i & 12) != 12; t++) {
			TAP(0) = t << 8 | t;
			for (k = 0; k < 2; k++)
				if ((SAMPLE & 0x200 << 2 * k) &&
				    !(done & 4 << (i + k))) {
					sum += t;
					done |= 4 << (i + k);
				}
		}
	}
	PHY_MODE = PHY_MODE & ~0x10;
	taps = sum >> 4;
	tap_len = udiv(udiv(32000000, MHZ), sum);
}

/* Trim the delay line's six cells until a tap is 11 to 13 ps long */
static void trim_taps(void)
{
	u32 trim, cell, s;
	int step;

	for (;;) {
		measure_taps();
		trim = TAP_TRIM;
		if (tap_len > 51)
			step = 1;
		else if (tap_len < 45)
			step = -1;
		else
			return;
		if ((trim & 0x3ffff) == (step > 0 ? 0x3ffff : 0))
			return;
		for (s = 0; s < 18; s += 3) {
			cell = trim >> s & 7;
			if (cell != (step > 0 ? 7 : 0))
				trim = (trim & ~(7 << s)) | (cell + step) << s;
		}
		TAP_TRIM = trim;
	}
}

/* Drive strength, against the resistor on ZQ: pull-up, then pull-down */
static void calibrate_drive(void)
{
	u32 side, val, n, good;

	ZQ = ZQ | 0x400;
	for (side = 0; side < 2; side++)
		for (val = 0; val < 8; val++) {
			field(ZQ_REG, side * 4, 3, val);
			good = 0;
			for (n = 0; n < 4; n++) {
				ZQ = ZQ | 0x800;
				if (SAMPLE & 0x20000 >> side)
					good++;
				ZQ = ZQ & ~0x800;
			}
			if (good == 4)
				break;
		}
	ZQ = ZQ & ~0x400;
	val = ZQ & 0x3ff;
	field(DRV_PULLUP_REG, 4, 8, val);
	field(DRV_CA_REG, 0, 8, val);
	field(DRV_DQ0_REG, 0, 8, val);
	field(RX_CFG0_REG, 0, 8, val);
}

/* The controller's clock against the PHY's: the first rising edge */
static void align_clock(void)
{
	u32 phase, tap, n, high, low = 0;

	for (phase = 0; phase < 16; phase++)
		for (tap = 0; tap <= taps; tap++) {
			CLK_ALIGN = tap << 3 | (phase & 7);
			high = 0;
			if (!low) {
				for (n = 0; n < 3; n++)
					if (CLK_ALIGN & 0x400)
						high++;
				low = !high;
			} else {
				for (n = 0; n < 6; n++)
					if (CLK_ALIGN & 0x400)
						high++;
				if (high > 2)
					return;
			}
		}
}

static u32 six_phases(u32 p)
{
	return p | p << 3 | p << 6 | p << 9 | p << 12 | p << 15;
}

static u32 four_taps(u32 t)
{
	return t | t << 6 | t << 12 | t << 18;
}

static u32 lane_phase(u32 p)
{
	return (p & 7) | (p & 3) << 3;
}

/* Turn one data phase register by as much as the clock has moved */
static void turn_phase(u32 reg, u32 by)
{
	u32 v = REG(reg), p;

	p = by + (v >> 3 & 7);
	v = (v & ~0x3f) | (p & 1) | (p & 3) << 1 | (p & 7) << 3;
	p = by + (v >> 9 & 7);
	v = (v & ~0xfc0) | (p & 1) << 6 | (p & 3) << 7 | (p & 7) << 9;
	p = by + (v >> 15 & 7);
	v = (v & ~0x3f000) | (p & 1) << 12 | (p & 3) << 13 | (p & 7) << 15;
	p = by + (v >> 20 & 7);
	v = (v & ~0x7c0000) | (p & 3) << 18 | (p & 7) << 20;
	REG(reg) = v;
}

static void train_ck(void)
{
	u32 before = CK_PHASE;
	u32 state = SEARCH, low = 0, high = 0;
	u32 phase, tap, seen, n, p, t;

	CK_TAP = 0x03000000;
	for (phase = 0; phase < 16 && state != DONE; phase++) {
		CK_PHASE = six_phases(phase & 7);
		for (tap = 0; tap <= taps && state != DONE; tap++) {
			CK_PHASE = tap << 24 | tap << 18 | six_phases(phase & 7);
			CK_TAP = 0x03000000 | four_taps(tap);
			seen = 0;
			for (n = 0; n < 4; n++)
				seen |= CK_TAP >> 26;
			seen &= 1;
			if (state == SEARCH) {
				low = seen ? 0 : low + 1;
				if (low > 2)
					state = IN;
			} else {
				high = seen ? high + 1 : 0;
				if (high == 3) {
					ck.phase = (phase + 5) & 7;
					ck.tap = tap;
					state = DONE;
				}
			}
		}
	}

	p = ck.phase;
	t = ck.tap;
	CK_PHASE = t << 24 | t << 18 | six_phases(p);
	CK_TAP = four_taps(t);
	n = (p + 3) & 3;
	CK_OUT = (t + 9) << 16 | t << 24 | n | (n << 2 & 4) |
		 ((p & 3) | (p << 2 & 4)) << 3;
	for (n = 0; n < CA_GROUPS; n++) {
		field(CA_PHASE_REG, 5 * n, 5, lane_phase(p + ca_offset[n].phase));
		field(CA_TAP_REG, 6 * n, 6, t + ca_offset[n].tap);
	}
	for (n = 0; n < 4; n++)
		turn_phase(PHASE_REG(n), (p - (before >> (3 * n + 6))) & 7);
	dq_phase = p;
}

static void dram_init(void)
{
	PHY_MODE = 0xf;
	mode_register(MR2);
	mode_register(MR3);
	mode_register(MR1);
	mode_register(MR0);
	DRAM_CTRL = CTRL | CTRL_RESET;
	DRAM_TIMING1 = TIMING1;
	DRAM_TIMING2 = TIMING2;
	DRAM_TIMING3 = TIMING3;
	DRAM_TIMING4 = TIMING4;
	delay(800);
	DRAM_RESET = 1;
}

static void mpr_on(void)
{
	DRAM_MR = MR3 | MR3_MPR;
	DRAM_CMD = 1;
}

static void normal_mode(u32 mr)
{
	mode_register(mr);
	DRAM_CTRL = CTRL;
}

static void gate_phase(u32 n, u32 phase)
{
	field(PHASE_REG(n), 18, 2, phase);
	field(PHASE_REG(n), 20, 3, phase);
}

static u32 gate_sample(u32 mode)
{
	u32 v;

	PHY_MODE = mode | 0x20;
	DRAM_CTRL = CTRL | CTRL_MPR_READ;
	delay(10);
	v = SAMPLE >> 4 & 0xf;
	PHY_MODE = mode;
	return v;
}

static void train_gate(void)
{
	u32 cfg0 = RX_CFG0, cfg1 = RX_CFG1, mode = PHY_MODE;
	u32 state[2] = { SEARCH, SEARCH }, lows[2] = { 0, 0 };
	u32 at_coarse[2], at_phase[2], at_tap[2];
	u32 coarse, phase, tap, lane, n, any, all, found = 0;
	u32 c, p, sample_mode = 0;

	field(RX_CFG0_REG, 13, 3, 2);
	field(RX_CFG0_REG, 10, 3, 3);
	field(RX_CFG1_REG, 13, 3, 2);
	field(RX_CFG1_REG, 10, 3, 3);
	PHY_MODE = mode | 0x280;
	mpr_on();
	DRAM_CTRL = CTRL | CTRL_MPR;
	DRAM_MR = BA_LATCH;

	for (coarse = 0; coarse < 5 && found != 3; coarse++) {
		for (lane = 0; lane < 2; lane++)
			field(TAP_REG(lane), 26, 2, coarse);
		for (phase = 1; phase < 5 && found != 3; phase++) {
			for (n = 0; n < 4; n++)
				gate_phase(n, phase + dq_phase);
			for (tap = 0; tap <= taps >> 2 && found != 3; tap++) {
				for (lane = 0; lane < 2; lane++)
					field(TAP_REG(lane), 28, 4, tap);
				any = 0;
				all = 0xf;
				sample_mode = PHY_MODE;
				for (n = 0; n < 4; n++) {
					c = gate_sample(sample_mode);
					any |= c;
					all &= c;
				}
				for (lane = 0; lane < 2; lane++) {
					n = 1 << lane;
					if (state[lane] == SEARCH) {
						state[lane] = IN;
					} else if (state[lane] == IN) {
						lows[lane] = any & n ? 0 :
							     lows[lane] + 1;
						if (lows[lane] > 2)
							state[lane] = INSIDE;
					} else if (state[lane] == INSIDE &&
						   all & n) {
						state[lane] = DONE;
						found |= n;
						at_coarse[lane] = coarse;
						at_phase[lane] = phase;
						at_tap[lane] = tap;
					}
				}
			}
		}
	}

	if (found == 3)
		for (lane = 0; lane < 2; lane++) {
			c = at_coarse[lane];
			p = at_phase[lane];
			if (!c)
				p -= 1;
			else if (p > 1)
				p -= 2;
			else {
				c--;
				p += 2;
			}
			p += dq_phase;
			field(TAP_REG(lane), 26, 2, c);
			gate_phase(lane, p);
			field(TAP_REG(lane), 28, 4, at_tap[lane]);
		}
	for (n = 0; n < 4; n++)
		gate_sample(sample_mode);

	normal_mode(MR3);
	RX_CFG0 = cfg0;
	RX_CFG1 = cfg1;
	PHY_MODE = mode;
}

/* Lengths in units of 100 ps, a nibble each */
static u32 add_window(u32 windows, u32 length)
{
	return windows << 4 | udiv(length * tap_len, 400);
}

/* The strobe's delay in the read eye of each half of a byte lane */
static void train_read(void)
{
	u32 state[4] = { SEARCH, SEARCH, SEARCH, SEARCH };
	u32 count[4] = { 0, 0, 0, 0 };
	int first[4] = { -1, -1, -1, -1 }, last[4], val;
	u32 at[4];
	u32 good, done = 0, windows = 0, all, n, k, v;

	DRAM_CTRL = CTRL | CTRL_MPR;
	DFI_OWNER = 1;
	mpr_on();
	DRAM_MR = BA_LATCH;
	delay(1);

	for (val = 0; val < 128 && done != 0xf; val++) {
		all = val * 0x01010101;
		RX_TAP(0) = all;
		RX_TAP(1) = all;
		DRAM_CTRL = CTRL | CTRL_MPR_READ;
		RX_PATTERN = 0;
		good = 0xff;
		for (n = 0; n < 4; n++) {
			v = RX_COMPARE(n);
			for (k = 0; k < 4; k++)
				if ((v >> 4 * k & 0x000f000f) != 0x000f0000)
					good &= ~(1 << k);
		}
		for (k = 0; k < 4; k++) {
			n = good >> k & 1;
			count[k]++;
			if (state[k] == SEARCH) {
				count[k] = 0;
				if (n)
					state[k] = IN;
				else
					first[k] = val;
			} else if (state[k] == IN) {
				if (count[k] > 4)
					state[k] = INSIDE;
				else if (!n)
					state[k] = SEARCH;
			} else if (state[k] == INSIDE && !n) {
				state[k] = DONE;
				last[k] = val;
				done |= 1 << k;
			}
		}
	}

	if (done == 0xf) {
		for (k = 0; k < 4; k++) {
			windows = add_window(windows, last[k] - first[k]);
			if (first[k] >= 0)
				at[k] = (first[k] + last[k]) >> 1;
			else if (last[k] + 3 > (int)taps)
				at[k] = last[k] + 3 - taps;
			else
				at[k] = 0;
		}
		R_RX_WINDOW = windows;
		for (k = 0; k < 2; k++)
			RX_TAP(k) = at[2 * k] * 0x0101 |
				    at[2 * k + 1] * 0x01010000;
	}
	normal_mode(MR3);
}

/* Write levelling: the DRAM samples the clock with each lane's strobe */
static void train_strobe(void)
{
	u32 state[2] = { SEARCH, SEARCH }, lows[2] = { 0, 0 };
	struct pos first[2], now, mid[2];
	u32 mode, zero, one, v, n, lane, done = 0;

	DRAM_CTRL = CTRL | CTRL_WRLVL;
	mode_register(MR1 | MR1_WRLVL);
	mode = PHY_MODE;

	for (now.phase = 1; now.phase < 6 && done != 3; now.phase++) {
		for (lane = 0; lane < 2; lane++)
			field(PHASE_REG(lane), 0, 6, code(now.phase + dq_phase));
		for (now.tap = 0; now.tap <= taps && done != 3; now.tap++) {
			for (lane = 0; lane < 2; lane++)
				field(TAP_REG(lane), 16, 8, now.tap);
			PHY_MODE = mode | 0x40;
			zero = 3;
			one = 3;
			for (n = 0; n < 4; n++) {
				v = WRLVL_SAMPLE;
				for (lane = 0; lane < 2; lane++)
					if (v >> 8 * lane & 0xff)
						zero &= ~(1 << lane);
					else
						one &= ~(1 << lane);
			}
			PHY_MODE = mode;
			for (lane = 0; lane < 2; lane++) {
				if (state[lane] == SEARCH) {
					lows[lane] += zero >> lane & 1;
					if (lows[lane] > 2)
						state[lane] = IN;
				} else if (state[lane] == IN) {
					if (zero >> lane & 1)
						continue;
					first[lane] = now;
					state[lane] = INSIDE;
				} else if (state[lane] == INSIDE &&
					   one >> lane & 1) {
					mid[lane] = middle(first[lane], now);
					state[lane] = DONE;
					done |= 1 << lane;
				}
			}
		}
	}

	if (done == 3)
		for (lane = 0; lane < 2; lane++) {
			field(PHASE_REG(lane), 0, 6,
			      code(mid[lane].phase + dq_phase));
			field(TAP_REG(lane), 16, 8, mid[lane].tap);
		}
	normal_mode(MR1);
}

/* The data's delay in the write eye of each half of a byte lane */
static void train_write(void)
{
	u32 state[4] = { SEARCH, SEARCH, SEARCH, SEARCH };
	u32 count[4];
	struct pos first[4], last[4], now, mid[4];
	u32 bad, done = 0, windows = 0, k, v, tap = 0;

	for (now.phase = 8; now.phase < 15 && done != 0xf; now.phase++) {
		v = code(now.phase + dq_phase);
		for (k = 0; k < 4; k++)
			field(PHASE_REG(k), 6, 12, v << 6 | v);
		for (now.tap = 0; now.tap <= taps && done != 0xf; now.tap++) {
			tap = now.tap;
			for (k = 0; k < 2; k++)
				field(TAP_REG(k), 0, 16, tap << 8 | tap);
			bad = bist(0x7018 + tap, 1);
			for (k = 0; k < 4; k++) {
				v = bad >> 4 * k & 0xf;
				if (state[k] == SEARCH) {
					count[k] = 0;
					if (v)
						continue;
					first[k] = now;
					state[k] = IN;
				} else if (state[k] == IN) {
					if (++count[k] > 10)
						state[k] = INSIDE;
					if (v)
						state[k] = SEARCH;
				} else if (state[k] == INSIDE && v) {
					last[k] = now;
					state[k] = DONE;
					done |= 1 << k;
				}
			}
		}
	}

	if (done == 0xf) {
		for (k = 0; k < 4; k++) {
			windows = add_window(windows,
					     distance(first[k], last[k]));
			mid[k] = middle(first[k], last[k]);
		}
		R_TX_WINDOW = windows;
		for (k = 0; k < 2; k++) {
			field(PHASE_REG(k), 6, 12,
			      code(mid[2 * k].phase + dq_phase) << 6 |
			      code(mid[2 * k + 1].phase + dq_phase));
			field(TAP_REG(k), 0, 16,
			      mid[2 * k + 1].tap << 8 | mid[2 * k].tap);
		}
	}
	bist(0x7019 + tap, 1);
	PHY_POWER = 0x0fffffff;
	bist(0x7019 + tap, 1);
}

static void check_patterns(void)
{
	u32 i, bad = 0, good = 0;

	for (i = 0; i < 16; i++) {
		BIST_DATA = i * 0x11;
		bad = bist(0x3fa9 + i, 32);
		if (!bad && ++good == 3)
			break;
	}
	R_PATTERN = (good << 4 & 0xff) | (i & 0xf) | bad;
}

/* Clock and DRAM again, with other offsets for command and address */
static void restart_dram(void)
{
	DFI_OWNER = 1;
	DRAM_CTRL = CTRL | CTRL_MANUAL;
	DRAM_RESET = 0x10100;
	PHY_POWER = 0x007804ff;
	PHY_POWER = 0x09ffffff;
	delay(200);
	DRAM_RESET = 0x10000;
	train_ck();
	delay(500);
	DRAM_RESET = 0;
	dram_init();
	delay(2000);
	DRAM_CTRL = CTRL;
	PHY_POWER = 0x0fffffff;
}

/* Where between two clock edges the DRAM takes its commands best */
static void train_ca(void)
{
	struct pos *ca = &ca_offset[2];
	struct pos now, first = { 0, 0 }, last = { 0, 0 };
	u32 state = SEARCH, count = 0, n, bad;

	for (now.phase = 6; now.phase < 13 && state != DONE; now.phase++)
		for (now.tap = 0; now.tap < taps && state != DONE;
		     now.tap += 2) {
			*ca = now;
			restart_dram();
			for (n = 0, bad = 0; n < 100 && !bad; n++)
				bad = bist(0x06000000, 128);
			count++;
			if (state == SEARCH) {
				count = 0;
				if (bad)
					continue;
				first = now;
				state = IN;
			} else if (state == IN) {
				if (count > 10)
					state = INSIDE;
				if (bad)
					state = SEARCH;
			} else if (bad) {
				last = now;
				state = DONE;
			}
		}

	*ca = middle(first, last);
	R_CA_WINDOW = udiv(distance(first, last) * (tap_len >> 2), 100);
	restart_dram();
	bist(0x5000, 32);
}

void ddrfw(void)
{
	static const struct pos ca_start[CA_GROUPS] = {
		{ 1, 8 }, { 1, 8 }, { 2, 4 }, { 1, 8 }, { 1, 8 }
	};
	u32 i, bad;

	for (i = 0; i < CA_GROUPS; i++)
		ca_offset[i] = ca_start[i];

	MCU_MODE = 0;
	DBG_UART(4) = 6;
	DBG_UART(4) = 2;
	DBG_UART(0) = 0x21;
	setup();

	status(PHASE_CALIBRATE);
	trim_taps();
	calibrate_drive();
	delay(1000);
	DRAM_RESET = 0x10000;
	align_clock();

	status(PHASE_CA);
	train_ck();

	status(PHASE_DRAM);
	delay(2000);
	DRAM_RESET = 0;
	dram_init();

	status(PHASE_READ);
	train_gate();
	train_read();

	status(PHASE_WRITE);
	train_strobe();
	train_write();

	status(PHASE_PATTERN);
	RX_PATTERN = 0x08000000;
	check_patterns();

	status(PHASE_CA_SWEEP);
	train_ca();

	status(PHASE_VERIFY);
	bad = bist(0, 32);
	DRAM_CTRL = CTRL | CTRL_MANUAL;
	if (!bad)
		status(PHASE_DONE);
}

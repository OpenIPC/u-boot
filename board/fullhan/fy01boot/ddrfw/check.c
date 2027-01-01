// SPDX-License-Identifier: GPL-2.0+
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned int u32;
typedef unsigned char u8;
typedef unsigned short u16;

#define RAM_SIZE	0x2800
#define MAX_TRACE	1500000

#define LANE2		0x4000014c
#define LANE3		0x40000154

struct access {
	u32 addr, val, write, pc;
	unsigned long long at;
};

struct phy {
	u32 r[0x200];
	u32 seed, reads, polls, mode;
	u32 thr[16], zq[2], lo, hi, ck_lo, ck_hi, gate[2], rx0[4], rx1[4];
	u32 wl0[2], wl1[2], tx0[4], tx1[4], ca0, ca1, result, noise, last;
};

struct cpu {
	u8 ram[RAM_SIZE], valid[RAM_SIZE];
	u32 r[16], n, z, c, v;
	unsigned long long cycles;
	struct access *trace;
	u32 count, garbage, stack, top;
	u32 undefined;		/* from this access on, counted from 1 */
	u8 *covered;
	struct phy phy;
};

static u32 image_size[2];
static u8 image[2][RAM_SIZE], covered[2][RAM_SIZE];

static u32 hash(u32 a, u32 b)
{
	a ^= b * 0x9e3779b1;
	a ^= a >> 15;
	a *= 0x85ebca6b;
	a ^= a >> 13;
	a *= 0xc2b2ae35;
	return a ^ a >> 16;
}

static u32 pick(struct phy *p, u32 *n, u32 lo, u32 hi)
{
	return lo + hash(p->seed, 1000 + (*n)++) % (hi - lo + 1);
}

static void phy_init(struct phy *p, u32 seed)
{
	u32 n = 0, i, wild;

	memset(p, 0, sizeof(*p));
	p->seed = seed;
	p->mode = seed % 4 == 3 ? 2 : seed % 4 == 2 ? 1 : 0;
	wild = p->mode == 1;
	p->noise = pick(p, &n, 0, 3) ? 0 : pick(p, &n, 50, 3000);
	for (i = 0; i < 16; i++)
		p->thr[i] = pick(p, &n, 14, wild ? 50 : 26);
	for (i = 0; i < 2; i++)
		p->zq[i] = pick(p, &n, 0, wild ? 8 : 7);
	p->lo = pick(p, &n, 0, 150);
	p->hi = p->lo + pick(p, &n, 1, 60);
	p->ck_lo = pick(p, &n, 0, 200);
	p->ck_hi = p->ck_lo + pick(p, &n, 2, wild ? 400 : 60);
	for (i = 0; i < 2; i++) {
		p->gate[i] = pick(p, &n, 5, wild ? 160 : 120);
		p->wl0[i] = pick(p, &n, 20, 60);
		p->wl1[i] = p->wl0[i] + pick(p, &n, 0, wild ? 120 : 20);
	}
	for (i = 0; i < 4; i++) {
		p->rx0[i] = pick(p, &n, 0, wild ? 60 : 20);
		p->rx1[i] = p->rx0[i] + pick(p, &n, wild ? 0 : 8, 60);
		p->tx0[i] = pick(p, &n, 0, 40);
		p->tx1[i] = p->tx0[i] + pick(p, &n, wild ? 0 : 14, 60);
	}
	p->ca0 = pick(p, &n, 0, wild ? 80 : 30);
	p->ca1 = p->ca0 + pick(p, &n, wild ? 0 : 30, 80);
	p->result = pick(p, &n, 0, 3) ? 0 : hash(seed, 77) & 0xffff;
}

#define R(o)	p->r[(o) / 4]

static u32 phase_of(u32 code)
{
	static const u8 codes[8] = { 0, 0xb, 0x14, 0x1f, 0x20, 0x2b, 0x34, 0x3f };
	u32 i;

	for (i = 0; i < 8; i++)
		if (codes[i] == (code & 0x3f))
			return i;
	return 0;
}

/* From the clock, which the phases are turned with */
static u32 position(struct phy *p, u32 phase, u32 tap)
{
	return ((phase - R(0x10c)) & 7) * 20 + tap;
}

static u32 bist_result(struct phy *p)
{
	u32 cmd = R(0x500), k, res = 0, pos, reg, tap;

	if (cmd >= 0x7018 && cmd < 0x7100) {
		for (k = 0; k < 4; k++) {
			reg = R(0x128 + 4 * (k / 2));
			tap = R(0x138 + 8 * (k / 2)) >> 8 * (k & 1) & 0xff;
			pos = position(p, phase_of(reg >> (k & 1 ? 6 : 12)), tap);
			if (pos < p->tx0[k] || pos > p->tx1[k])
				res |= (1 + hash(p->seed, pos) % 15) << 4 * k;
		}
		return res;
	}
	if (cmd == 0x6000000) {
		pos = position(p, (R(0x11c) >> 10 & 7) + 2,
			       (R(0x120) >> 12 & 0x3f) - (R(0x110) & 0x3f));
		return pos < p->ca0 || pos > p->ca1 ? 1 : 0;
	}
	if (cmd >= 0x3fa9 && cmd < 0x3fb9)
		return hash(p->seed, cmd) % 3 ? 0 : p->result;
	return p->result;
}

static u32 phy_read(struct phy *p, u32 o)
{
	u32 v = R(o), x, i, k, t, pos;

	p->reads++;
	if (o == 0x508) {
		if (p->polls) {
			p->polls--;
			return 1 + hash(p->seed, p->reads) % 7;
		}
		if (p->mode == 2)
			return hash(p->seed, p->reads / 40) % 3 ? 0 :
			       (hash(p->seed, p->reads) & 0xffff) << 16;
		return bist_result(p) << 16;
	}
	if (o != 0x110 && o != 0x168 && o != 0x16c && o != 0x510 &&
	    (o < 0x440 || o > 0x44c))
		return v;
	if (p->mode == 2) {
		x = hash(p->seed, p->reads / (1 + hash(p->seed, p->reads / 97) % 30));
		if (o >= 0x440 && o <= 0x44c)
			return hash(p->seed, p->reads / 60) & 1 ? 0xffff0000 :
			       x & 1 ? 0xffff0000 : x;
		return x % 3 == 0 ? 0 : x % 3 == 1 ? ~0u : x;
	}
	x = 0;
	switch (o) {
	case 0x110:
		pos = (R(0x10c) & 7) * 22 + (v & 0x3f);
		x = (v & 0x3ffffff) | (pos >= p->ck_lo && pos < p->ck_hi ? 0 : 1) << 26;
		break;
	case 0x168:
		for (k = 0; k < 2; k++) {
			pos = position(p, phase_of(R(0x128 + 4 * k)),
				       R(0x138 + 8 * k) >> 16 & 0xff);
			if (pos >= p->wl1[k])
				x |= 0xff << 8 * k;
			else if (pos >= p->wl0[k])
				x |= (hash(p->seed, p->reads) & 0xff) << 8 * k;
		}
		break;
	case 0x16c:
		i = phase_of(R(0x128) >> 6);
		t = R(0x174) >> 3 & 7;
		for (k = 0; k < 2; k++) {
			if (!(R(0x138) & 0xffff)) {
				if ((R(0x140) & 0xff) <
				    p->thr[(i * 2 + k) & 15] + (int)t - 3)
					x |= 0x200 << 2 * k;
			} else if ((R(0x138) & 0xff) >=
				   p->thr[(i * 2 + 5 + k) & 15] + (int)t - 3) {
				x |= 0x200 << 2 * k;
			}
			if ((R(0x178) >> 4 * k & 7) >= p->zq[k])
				x |= 0x20000 >> k;
			pos = (R(0x138 + 8 * k) >> 26 & 3) * 32 +
			      (((R(0x128 + 4 * k) >> 20) - R(0x10c)) & 7) * 6 +
			      (R(0x138 + 8 * k) >> 28);
			if (pos >= p->gate[k])
				x |= 0x10 << k;
		}
		break;
	case 0x510:
		pos = (v & 7) * 22 + (v >> 3 & 0x3f);
		x = v | (pos >= p->lo && pos < p->hi ? 0 : 0x400);
		break;
	default:
		for (k = 0; k < 4; k++) {
			t = R(0x13c + 8 * (k / 2)) >> 16 * (k & 1) & 0xff;
			x |= (t >= p->rx0[k] && t <= p->rx1[k] ? 0x000f0000 :
			      hash(p->seed, t * 4 + k) & 0x000f000f) << 4 * k;
		}
	}
	if (p->noise && hash(p->seed ^ 0x55, p->reads) % p->noise == 0)
		x ^= 1u << hash(p->seed, p->reads) % 32;
	return x;
}

static void fault(struct cpu *s, const char *fmt, ...)
{
	va_list a;

	va_start(a, fmt);
	printf("pc %x: ", s->r[15]);
	vprintf(fmt, a);
	printf("\n");
	exit(2);
}

static void note(struct cpu *s, u32 addr, u32 val, u32 write)
{
	struct access *a = &s->trace[s->count];

	s->count++;
	*a = (struct access){ addr, val, write, s->r[15], s->cycles };
}

static u32 load(struct cpu *s, u32 a, int len)
{
	u32 v = 0, i;

	if (a % len)
		fault(s, "unaligned %x", a);
	if (a + len <= RAM_SIZE) {
		for (i = 0; i < (u32)len; i++) {
			v |= s->ram[a + i] << 8 * i;
			if (!s->valid[a + i]) {
				s->garbage++;
				if (!s->undefined)
					s->undefined = s->count + 1;
				s->valid[a + i] = 1;
			}
		}
		return v;
	}
	if (len != 4 || a >> 12 != 0x40000 || (a & 0xfff) >= 0x800)
		fault(s, "load %x", a);
	v = phy_read(&s->phy, a & 0xfff);
	note(s, a, v, 0);
	return v;
}

static void store(struct cpu *s, u32 a, u32 v, int len)
{
	u32 i;

	if (a % len)
		fault(s, "unaligned %x", a);
	if (a + len <= RAM_SIZE) {
		for (i = 0; i < (u32)len; i++) {
			s->ram[a + i] = v >> 8 * i;
			s->valid[a + i] = 1;
		}
		return;
	}
	if (a == 0xe000e100)
		return;
	if (len != 4 || ((a >> 12 != 0x40000 || (a & 0xfff) >= 0x800) &&
			 a >> 12 != 0x30000))
		fault(s, "store %x", a);
	if ((a == LANE2 || a == LANE3) && s->undefined == s->count + 1)
		s->undefined = 0;
	note(s, a, v, 1);
	if (a >> 12 == 0x40000) {
		s->phy.r[(a & 0xfff) / 4] = v;
		if ((a & 0xfff) == 0x504)
			s->phy.polls = hash(s->phy.seed, s->phy.reads) % 4;
	}
}

static u32 nz(struct cpu *s, u32 v)
{
	s->n = v >> 31;
	s->z = !v;
	return v;
}

static u32 add(struct cpu *s, u32 a, u32 b, u32 c)
{
	unsigned long long u = (unsigned long long)a + b + c;
	u32 v = u;

	s->c = u >> 32;
	s->v = (~(a ^ b) & (a ^ v)) >> 31;
	return nz(s, v);
}

static u32 shift(struct cpu *s, u32 op, u32 a, u32 n)
{
	if (!n)
		return nz(s, a);
	switch (op) {
	case 0:
		s->c = n <= 32 ? a >> (32 - n) & 1 : 0;
		return nz(s, n < 32 ? a << n : 0);
	case 1:
		s->c = n <= 32 ? a >> (n - 1) & 1 : 0;
		return nz(s, n < 32 ? a >> n : 0);
	default:
		if (n > 31) {
			s->c = a >> 31;
			return nz(s, (int)a >> 31);
		}
		s->c = a >> (n - 1) & 1;
		return nz(s, (int)a >> n);
	}
}

static int cond(struct cpu *s, u32 c)
{
	int t;

	switch (c >> 1) {
	case 0: t = s->z; break;
	case 1: t = s->c; break;
	case 2: t = s->n; break;
	case 3: t = s->v; break;
	case 4: t = s->c && !s->z; break;
	case 5: t = s->n == s->v; break;
	default: t = s->n == s->v && !s->z; break;
	}
	return c & 1 ? !t : t;
}

static int step(struct cpu *s)
{
	u32 *r = s->r, pc = r[15], op, d, n, m, i, a, next = pc + 2, cost = 1;

	if (pc + 2 > RAM_SIZE)
		fault(s, "off the end");
	op = s->ram[pc] | s->ram[pc + 1] << 8;
	s->covered[pc] = 1;
	d = op & 7;
	n = op >> 3 & 7;
	m = op >> 6 & 7;
	i = op >> 6 & 31;

	if (op < 0x1800) {
		r[d] = shift(s, op >> 11, r[n], i || op < 0x800 ? i : 32);
	} else if (op < 0x2000) {
		a = op & 0x400 ? m : r[m];
		r[d] = op & 0x200 ? add(s, r[n], ~a, 1) : add(s, r[n], a, 0);
	} else if (op < 0x4000) {
		d = op >> 8 & 7;
		a = op & 0xff;
		switch (op >> 11 & 3) {
		case 0: r[d] = nz(s, a); break;
		case 1: add(s, r[d], ~a, 1); break;
		case 2: r[d] = add(s, r[d], a, 0); break;
		case 3: r[d] = add(s, r[d], ~a, 1); break;
		}
	} else if (op < 0x4400) {
		switch (op >> 6 & 15) {
		case 0: r[d] = nz(s, r[d] & r[n]); break;
		case 1: r[d] = nz(s, r[d] ^ r[n]); break;
		case 2: r[d] = shift(s, 0, r[d], r[n] & 0xff); break;
		case 3: r[d] = shift(s, 1, r[d], r[n] & 0xff); break;
		case 4: r[d] = shift(s, 2, r[d], r[n] & 0xff); break;
		case 5: r[d] = add(s, r[d], r[n], s->c); break;
		case 6: r[d] = add(s, r[d], ~r[n], s->c); break;
		case 7:
			a = r[n] & 31;
			if (a)
				fault(s, "ror");
			break;
		case 8: nz(s, r[d] & r[n]); break;
		case 9: r[d] = add(s, 0, ~r[n], 1); break;
		case 10: add(s, r[d], ~r[n], 1); break;
		case 11: add(s, r[d], r[n], 0); break;
		case 12: r[d] = nz(s, r[d] | r[n]); break;
		case 13: r[d] = nz(s, r[d] * r[n]); break;
		case 14: r[d] = nz(s, r[d] & ~r[n]); break;
		case 15: r[d] = nz(s, ~r[n]); break;
		}
	} else if (op < 0x4800) {
		d |= op >> 4 & 8;
		n = op >> 3 & 15;
		a = n == 15 ? pc + 4 : r[n];
		switch (op >> 8 & 3) {
		case 0:
			r[d] += a;
			if (d == 15)
				fault(s, "add pc");
			break;
		case 1: add(s, r[d], ~a, 1); break;
		case 2:
			if (d == 15)
				fault(s, "mov pc");
			r[d] = a;
			break;
		case 3:
			if (op & 0x80)
				r[14] = next | 1;
			next = a & ~1u;
			cost = 3;
			break;
		}
	} else if (op < 0x5000) {
		r[op >> 8 & 7] = load(s, ((pc + 4) & ~3u) + (op & 0xff) * 4, 4);
		cost = 2;
	} else if (op < 0x6000) {
		a = r[n] + r[m];
		cost = 2;
		switch (op >> 9 & 7) {
		case 0: store(s, a, r[d], 4); break;
		case 1: store(s, a, r[d] & 0xffff, 2); break;
		case 2: store(s, a, r[d] & 0xff, 1); break;
		case 3: r[d] = (int)(signed char)load(s, a, 1); break;
		case 4: r[d] = load(s, a, 4); break;
		case 5: r[d] = load(s, a, 2); break;
		case 6: r[d] = load(s, a, 1); break;
		case 7: r[d] = (int)(short)load(s, a, 2); break;
		}
	} else if (op < 0x9000) {
		cost = 2;
		switch (op >> 11) {
		case 12: store(s, r[n] + i * 4, r[d], 4); break;
		case 13: r[d] = load(s, r[n] + i * 4, 4); break;
		case 14: store(s, r[n] + i, r[d] & 0xff, 1); break;
		case 15: r[d] = load(s, r[n] + i, 1); break;
		case 16: store(s, r[n] + i * 2, r[d] & 0xffff, 2); break;
		case 17: r[d] = load(s, r[n] + i * 2, 2); break;
		}
	} else if (op < 0xa000) {
		a = r[13] + (op & 0xff) * 4;
		cost = 2;
		if (op & 0x800)
			r[op >> 8 & 7] = load(s, a, 4);
		else
			store(s, a, r[op >> 8 & 7], 4);
	} else if (op < 0xb000) {
		r[op >> 8 & 7] = (op & 0x800 ? r[13] : (pc + 4) & ~3u) +
				 (op & 0xff) * 4;
	} else if (op >> 8 == 0xb0) {
		a = (op & 0x7f) * 4;
		r[13] += op & 0x80 ? -a : a;
	} else if ((op & 0xfe00) == 0xb400 || (op & 0xfe00) == 0xbc00) {
		u32 pop = op & 0x800, list = op & 0xff, count;

		if (op & 0x100)
			list |= pop ? 1 << 15 : 1 << 14;
		count = __builtin_popcount(list);
		cost = 1 + count + (pop && op & 0x100 ? 3 : 0);
		a = pop ? r[13] : r[13] - 4 * count;
		r[13] = pop ? r[13] + 4 * count : a;
		for (i = 0; i < 16; i++) {
			if (!(list >> i & 1))
				continue;
			if (!pop)
				store(s, a, r[i], 4);
			else if (i == 15)
				next = load(s, a, 4) & ~1u;
			else
				r[i] = load(s, a, 4);
			a += 4;
		}
	} else if ((op & 0xff00) == 0xb200) {
		switch (m & 3) {
		case 0: r[d] = (int)(short)r[n]; break;
		case 1: r[d] = (int)(signed char)r[n]; break;
		case 2: r[d] = r[n] & 0xffff; break;
		case 3: r[d] = r[n] & 0xff; break;
		}
	} else if ((op & 0xffc0) == 0xba00) {
		r[d] = __builtin_bswap32(r[n]);
	} else if (op == 0xbf00) {
		;
	} else if (op >> 12 == 0xc) {
		n = op >> 8 & 7;
		a = r[n];
		cost = 1;
		for (i = 0; i < 8; i++) {
			if (!(op >> i & 1))
				continue;
			if (op & 0x800)
				r[i] = load(s, a, 4);
			else
				store(s, a, r[i], 4);
			a += 4;
			cost++;
		}
		if (!(op & 0x800) || !(op >> n & 1))
			r[n] = a;
	} else if (op >> 12 == 0xd && (op >> 8 & 15) < 14) {
		if (cond(s, op >> 8 & 15)) {
			next = pc + 4 + (int)(signed char)op * 2;
			cost = 3;
		}
	} else if (op >> 11 == 0x1c) {
		next = pc + 4 + ((int)(op << 21) >> 20);
		cost = 3;
		if (next == pc)
			return 0;
	} else if (op >> 11 == 0x1e) {
		u32 lo = s->ram[pc + 2] | s->ram[pc + 3] << 8;

		if ((lo & 0xf800) != 0xf800)
			fault(s, "bl %x %x", op, lo);
		s->covered[pc + 2] = 1;
		r[14] = (pc + 4) | 1;
		next = pc + 4 + ((int)(op << 21) >> 9) + ((lo & 0x7ff) << 1);
		cost = 4;
	} else {
		fault(s, "instruction %04x", op);
	}
	r[15] = next;
	s->cycles += cost;
	if (r[13] < s->stack)
		s->stack = r[13];
	while (s->top < r[13])
		s->valid[s->top++] = 0;
	s->top = r[13];
	return 1;
}

static void run(struct cpu *s, int which, u32 seed)
{
	struct access *trace = s->trace;
	u32 i;

	memset(s, 0, sizeof(*s));
	s->trace = trace;
	s->covered = covered[which];
	for (i = 0; i < RAM_SIZE; i++)
		s->ram[i] = hash(seed, i);
	memcpy(s->ram, image[which], image_size[which]);
	memset(s->valid, 1, image_size[which]);
	phy_init(&s->phy, seed);
	s->r[13] = s->stack = s->top = load(s, 0, 4);
	s->r[15] = load(s, 4, 4) & ~1u;
	s->r[14] = ~0u;
	while (s->count < MAX_TRACE && step(s))
		;
}

static u32 mask(const struct access *a)
{
	if (!a->write)
		return ~0u;
	if (a->addr == 0x40000004)
		return ~0xffu;
	return ~0u;
}

static int skipped(const struct access *a)
{
	return a->write && (a->addr == LANE2 || a->addr == LANE3);
}

static const char *stage(const struct access *t, u32 n)
{
	static char buf[16];

	while (n--)
		if (t[n].addr == 0x40000004) {
			sprintf(buf, "%x", t[n].val >> 28);
			return buf;
		}
	return "0";
}

int main(int argc, char **argv)
{
	static struct cpu cpu[2];
	u32 runs = argc > 3 ? strtoul(argv[3], 0, 0) : 1000;
	u32 first = argc > 4 ? strtoul(argv[4], 0, 0) : 0;
	u32 k, seed, differ = 0, done = 0, undefined = 0, i, j, total = 0, unrun, halfwords, sooner = 0;
	u32 garbage[2] = { 0, 0 }, stack[2] = { ~0u, ~0u };
	static double least[0x200][0x200];
	static u32 gaps[0x200][0x200][3];
	FILE *f;

	if (argc < 3)
		return 2;
	for (k = 0; k < 2; k++) {
		cpu[k].trace = malloc(MAX_TRACE * sizeof(struct access));
		f = fopen(argv[1 + k], "rb");
		if (!f || !cpu[k].trace)
			return 2;
		image_size[k] = fread(image[k], 1, RAM_SIZE, f);
		fclose(f);
	}

	for (seed = first; seed < first + runs; seed++) {
		struct access *a = cpu[0].trace, *b = cpu[1].trace;
		unsigned long long ta = 0, tb = 0;
		u32 pa = 0;

		for (k = 0; k < 2; k++) {
			run(&cpu[k], k, seed);
			garbage[k] += cpu[k].garbage;
			if (cpu[k].stack < stack[k])
				stack[k] = cpu[k].stack;
		}
		for (i = j = 0;; i++, j++) {
			while (i < cpu[0].count && skipped(&a[i]))
				i++;
			while (j < cpu[1].count && skipped(&b[j]))
				j++;
			if (i >= cpu[0].count || j >= cpu[1].count)
				break;
			if (a[i].addr != b[j].addr || a[i].write != b[j].write ||
			    (a[i].val ^ b[j].val) & mask(&a[i]))
				break;
			if (a[i].addr >> 12 == 0x40000) {
				u32 da = a[i].at - ta, db = b[j].at - tb;
				u32 o = (a[i].addr & 0x7ff) / 4;
				double q = db / (double)(da ? da : 1);

				if (i && (!gaps[pa][o][0] || q < least[pa][o])) {
					least[pa][o] = q;
					gaps[pa][o][0] = 1;
					gaps[pa][o][1] = da;
					gaps[pa][o][2] = db;
				}
				pa = o;
			}
			ta = a[i].at;
			tb = b[j].at;
		}
		if ((i < cpu[0].count || j < cpu[1].count) &&
		    !(cpu[0].count == MAX_TRACE && cpu[1].count == MAX_TRACE &&
		      (i == MAX_TRACE || j == MAX_TRACE))) {
			if (cpu[0].undefined && i + 1 >= cpu[0].undefined) {
				undefined++;
			} else if (differ++ < 10) {
				printf("seed %u, step %s: access %u: ", seed,
				       stage(a, i), i);
				if (i < cpu[0].count)
					printf("%s %x %x (pc %x)", a[i].write ?
					       "write" : "read", a[i].addr,
					       a[i].val, a[i].pc);
				printf(" | ");
				if (j < cpu[1].count)
					printf("%s %x %x (pc %x)", b[j].write ?
					       "write" : "read", b[j].addr,
					       b[j].val, b[j].pc);
				printf("\n");
			}
		}
		total += i;
		done += cpu[0].phy.r[1] >> 28 == 14;
		if (getenv("LIST"))
			printf("seed %u mode %u: %u accesses, %llu / %llu cycles, status %x / %x, windows %x %x %x, garbage %u %u\n",
			       seed, cpu[0].phy.mode, cpu[0].count, cpu[0].cycles,
			       cpu[1].cycles, cpu[0].phy.r[1], cpu[1].phy.r[1],
			       cpu[0].phy.r[4], cpu[0].phy.r[5], cpu[0].phy.r[3],
			       cpu[0].garbage, cpu[1].garbage);
	}

	printf("%u runs, %u trained, %u accesses compared, %u runs differ,\n"
	       "%u more only after the first used memory it had not written\n",
	       runs, done, total, differ, undefined);
	for (k = 0; k < 2; k++) {
		printf("%s: %u bytes, stack down to %x, %u bytes read before written\n",
		       argv[1 + k], image_size[k], stack[k], garbage[k]);
	}
	for (i = 0; i < 0x200; i++)
		for (j = 0; j < 0x200; j++)
			if (gaps[i][j][0] && least[i][j] < 1) {
				printf("%03x, then %03x: after %u cycles, now %u\n",
				       i * 4, j * 4, gaps[i][j][1],
				       gaps[i][j][2]);
				sooner++;
			}
	if (getenv("COVERAGE"))
		for (k = 0; k < 2; k++) {
			unrun = halfwords = 0;
			for (i = 0xc0 * !!k + 0x80 * !k; i < image_size[k]; i += 2) {
				halfwords++;
				if (covered[k][i])
					continue;
				unrun++;
				if (i < 4 || covered[k][i - 2])
					printf("%s: not run: %x", argv[1 + k], i);
				if (covered[k][i + 2] || i + 2 >= image_size[k])
					printf(" to %x\n", i);
			}
			printf("%s: %u of %u halfwords run\n", argv[1 + k],
			       halfwords - unrun, halfwords);
		}
	return differ || sooner;
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Makes every call the secure monitor knows and prints the answers; with OURS also what the
 * vendor's does not come back from: a core that starts again at once, and one that sleeps. */
#include <stdint.h>

#define R8(a)	(*(volatile uint8_t *)(a))
#define R32(a)	(*(volatile uint32_t *)(a))
#define GICD	0x16001000
#define GICC	0x16002000
#define TIMER	(1u << 30)
#define N(a)	(sizeof(a) / sizeof((a)[0]))

asm(".section .start, \"ax\"\n.arm\n.globl _start\n_start: b 1f\n.space 0x1C\n"
    ".word 0x5F4B5452, 0x3000, 0, 0x23E00000\n"
    "1: cpsid aif\n ldr sp, =0x23E0F000\n bl main\n2: wfe\n b 2b\n"
    ".globl other_core\nother_core: cpsid aif\n ldr sp, =0x23E0E000\n bl second\n3: wfe\n b 3b\n"
    ".globl woken\nwoken: cpsid aif\n ldr sp, =0x23E0F000\n bl awake\n4: wfe\n b 4b\n"
    ".ltorg\n.text\n");

void other_core(void);
void woken(void);

static uint32_t r[4];

static void out(char c)
{
	R8(R8(0x1F220E00) & 2 ? 0x1F220E5C : 0x1F221000) = c;
}

static void text(const char *s)
{
	while (*s)
		out(*s++);
}

static void hex(uint32_t v)
{
	int i;

	for (i = 28; i >= 0; i -= 4)
		out("0123456789abcdef"[v >> i & 15]);
}

static uint32_t smc(uint32_t id, uint32_t a, uint32_t b, uint32_t c)
{
	register uint32_t r0 asm("r0") = id, r1 asm("r1") = a, r2 asm("r2") = b, r3 asm("r3") = c;

	asm volatile(".arch_extension sec\n smc #0" : "+r" (r0), "+r" (r1), "+r" (r2), "+r" (r3) : :
		     "ip", "memory");
	r[0] = r0;
	r[1] = r1;
	r[2] = r2;
	r[3] = r3;
	return r0;
}

static void call(uint32_t id, uint32_t a, uint32_t b, uint32_t c)
{
	int i;

	smc(id, a, b, c);
	text("<call ");
	hex(id);
	out(' ');
	hex(a);
	for (i = 0; i < 4; i++) {
		out(' ');
		hex(r[i]);
	}
	text(">\r\n");
}

static void alarm(uint32_t ticks)
{
	asm volatile("mcr p15, 0, %0, c14, c2, 0; mcr p15, 0, %1, c14, c2, 1; isb" : :
		     "r" (ticks), "r" (1));
}

static void alarm_on(void)
{
	R32(GICD) = 1;
	R32(GICD + 0x100) = TIMER;
	R32(GICC + 4) = 0xF0;
	R32(GICC) = 1;
}

static void wait_off(void)
{
	while (smc(0x84000004, 1, 0, 0) != 1)
		;
}

void second(void)
{
	text("<second 0>\r\n");
	smc(0x84000002, 0, 0, 0);
	text("<came back>");
}

void awake(uint32_t arg)
{
	uint32_t control;

	asm volatile("mrc p15, 0, %0, c1, c0, 0" : "=r" (control));
	text("<woken ");
	hex(arg);
	out(' ');
	hex(control & 0x1005);
	text(">\r\n");
	smc(0x84000003, 1, (uint32_t)other_core, 0);
	wait_off();
	text("<done 0>\r\n");
}

void main(void)
{
	static const uint32_t arch[] = {
		0x80000000, 0x80000001, 0x80000002, 0x80000003, 0x80007FFF, 0x80008000, 0x8000FF01,
		0x82000000, 0x82000301, 0x8200FF00, 0x8200FF01, 0x8200FF02, 0x8200FF03, 0xC200FF01,
		0xC200FF00, 0xC200FF03, 0x8400FF00, 0x8400FF01, 0x8400FF02, 0x8400FF03, 0xC400FF01,
		0x81000000, 0x83000000, 0x85000000, 0xB2000000, 0xBF00FF01, 0xC0000000, 0xC0000001,
		0x84000020, 0x84000040, 0x8400001F, 0xC4000020,
	};
	static const uint32_t wide[] = { 0xC2000300, 0xC4000001, 0xC4000003, 0xC400000A, 0xC400000E };
	static const uint32_t states[] = {
		1, 0x02000000, 0x01000000, 0x03000000, 0x04000000, 0x03010000, 0x00020000, 0x00010001,
		0x80000000, 0x01018000,
	};
	static const uint32_t cores[] = {
		0, 1, 2, 3, 0x100, 0x101, 0x10000, 0x01000000, 0x80000000, 0x80000001, 0xFFFFFFFF,
	};
	uint32_t i, k;

	for (i = 0; i < N(arch); i++)
		for (k = 0; k < 3; k++)
			call(arch[i], k, 7, 9);
	for (i = 0; i < N(wide); i++)
		call(wide[i], 0xFFFFFFFF, 0, 0);
	for (i = 0x7FFFFFFE; i < 0x80000006; i++)
		call(0x80000001, i, 0, 0);
	call(0x80000001, 0x80007FFF, 0, 0);
	for (i = 0; i < 0x20; i++) {
		call(0x8400000A, 0x84000000 + i, 0, 0);
		call(0x8400000A, 0xC4000000 + i, 0, 0);
		if (i > 4 && i != 8 && i != 9 && i != 10 && i != 14) {
			call(0x84000000 + i, 0, 0, 0);
			call(0xC4000000 + i, 0, 0, 0);
		}
	}
	call(0x84000000, 0, 0, 0);
	call(0xC4000000, 0, 0, 0);
	call(0xC4000002, 0, 0, 0);
	call(0xC4000008, 0, 0, 0);
	call(0xC4000009, 0, 0, 0);
	call(0x8400000A, 0x80000000, 0, 0);
	call(0x8400000A, 0x80000001, 0, 0);
	call(0x8400000A, 0x82000300, 0, 0);
	for (i = 0; i < N(states); i++)
		call(0x84000001, states[i], (uint32_t)woken, 0);
	for (i = 0; i < N(cores); i++) {
		call(0x84000004, cores[i], 0, 0);
		call(0xC4000004, cores[i], 0, 0);
		call(0x84000004, cores[i], 1, 0);
		if ((cores[i] & 0xFFFFFF) != 1)
			call(0x84000003, cores[i], (uint32_t)other_core, 0);
	}
	alarm_on();
	alarm(60000);
	call(0x84000001, 0, 0, 0);
	alarm(0);
	call(0x84000001, 0x00010000, (uint32_t)woken, 5);
	alarm(0x7FFFFFFF);
	smc(0x84000003, 1, (uint32_t)other_core, 0);
	wait_off();
	call(0x84000004, 1, 0, 0);
#ifdef OURS
	smc(0x84000003, 1, (uint32_t)other_core, 0);
	wait_off();
	alarm(60000);
	smc(0x84000001, 0x00010000, (uint32_t)woken, 0x1234);
	text("<not woken>\r\n");
#endif
	text("<done 0>\r\n");
}

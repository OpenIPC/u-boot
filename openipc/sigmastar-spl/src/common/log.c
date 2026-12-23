/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"

#define TIMES_IPL	0xA000F000u
#define TIMES_UBOOT	0xA000F400u
#define TIMES_MAX	25

struct stamp {
	uint32_t us, mark;
	char name[32];
};

struct stamps {
	uint32_t count;
	struct stamp at[TIMES_MAX];
};

void post(uint32_t code)
{
	if (CFG_POST_CODES)
		*(volatile uint32_t *)REG(MAILBOX, 0x00) = code;
}

void times_init(void)
{
	if (!CFG_BOOT_TIMES)
		return;
	*(volatile uint32_t *)TIMES_IPL = 0;
	*(volatile uint32_t *)TIMES_UBOOT = 0;
}

void stamp(uint32_t mark, const char *name)
{
	volatile struct stamps *t = (volatile struct stamps *)TIMES_IPL;
	volatile struct stamp *s;
	uint32_t lo, hi;
	unsigned int i;

	if (!CFG_BOOT_TIMES || t->count >= TIMES_MAX)
		return;
	asm volatile("isb; mrrc p15, 0, %0, %1, c14" : "=r" (lo), "=r" (hi));
	s = &t->at[t->count];
	s->us = lo / 6;
	s->mark = mark;
	for (i = 0; i < sizeof(s->name); i++) {
		s->name[i] = *name;
		if (*name && i < sizeof(s->name) - 2)
			name++;
		else
			name = "";
	}
	t->count++;
}

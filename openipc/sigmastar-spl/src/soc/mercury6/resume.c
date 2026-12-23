/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define MRS_STROBE	(DIG(0x00) + 1)

static void strobe(uint8_t bank)
{
	rmw8(MRS_STROBE, 0x1E, bank);
	rmw8(MRS_STROBE, 1, 0);
	rmw8(MRS_STROBE, 0, 1);
	rmw8(MRS_STROBE, 1, 0);
}

void resume_drive(void)
{
	rmw8(ANA(0x00), 0, 0x08);
	rmw8(ANA(0x00), 0, 0x10);
	rmw8(ANA(0x00) + 1, 0, 0x60);
	rmw8(ANA(0x0C) + 1, 0, 0x20);
	rmw8(ANA(0x0C) + 1, 0, 0x60);
}

void resume_exit(void)
{
	w16(DIG(0x70), 0);
	clients_mask(0xFFFE, 0xFFFF);
	w16(REG(MIU_ANA2, 0x73), 0x00FE);
	delay_ticks(TICKS_1MS);
	w16(DIG(0x0C), 0x0400);
	rmw8(DIG(0x00), 0x30, 0x20);
	strobe(4);
	strobe(2);
	delay_ticks(TICKS_1MS);
	w16(DIG(0x00), 0x202E);
	delay_ticks(TICKS_1MS);

	rmw8(ANA(0x00), 0, 8);
	rmw8(ANA(0x00), 0x10, 0);
	rmw8(ANA(0x00) + 1, 0x60, 0);
	rmw8(ANA(0x0C) + 1, 0, 0x20);
	rmw8(ANA(0x0C) + 1, 0x60, 0x20);
	delay_ticks(TICKS_1MS);
	rmw8(DIG(0x01) + 1, 0xF0, 0);
	rmw8(ANA(0x2A), 0x70, 0);
	rmw8(ANA(0x04), 0, 0x3F);
	fifo_reset();
	rmw8(MRS_STROBE, 0x20, 0);
	w16(REG(MIU_ANA2, 0x73), 0x00FE);
	strobe(2);
	rmw8(DIG(0x00), 0x30, 0);
	delay_ticks(TICKS_1MS);
	rmw8(DIG(0x00), 0, 0x10);
	delay_ticks(TICKS_1MS);
	w16(DIG(0x0F), 0x8C08);
	clients_mask(0, 0);
	w16(REG(MIU_ANA2, 0x73), 0);
}

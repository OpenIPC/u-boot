/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#if CFG_RESUME

#define MARK		REG(PM_CLKGEN, 0x12)
#define MARK_SLEPT	0xBABE
#define UART_PM		REG(PM_CLKGEN, 0x09)

int resume_wanted(void)
{
	if (r16(MARK) != MARK_SLEPT)
		return 0;
	rmw16(REG(PM_USB_CTRL, 0x04), 0, 1);
	w16(MARK, 0);
	w8(REG(PM_CLKGEN, 0x37), 0);
	rmw16(REG(PM_CLKGEN, 0x1C), 0x000C, 0);
	if (!(r16(UART_PM) & 0x8000))
		return 1;
	rmw16(REG(PM_CLKGEN, 0x22), 0x7C00, 0);
	rmw16(UART_PM, 0x8000, 0);
	return 0;
}

static void clients(uint16_t first, uint16_t rest)
{
	w16(REG(MIU_DIG, 0x23), first);
	w16(REG(MIU_DIG, 0x33), rest);
	w16(REG(MIU_DIG, 0x43), rest);
	w16(REG(MIU_DIG, 0x53), rest);
	w16(REG(MIU_ANA2, 0x03), rest);
	w16(REG(MIU_ANA2, 0x13), rest);
}

void __attribute__((noreturn)) resume(void)
{
	static const struct setting refresh[] = {
		{ MIU_DIG, 0x0C, WORD, 0x0400 }, { MIU_DIG, 0x00, WORD, 0x002F },
		{ MIU_DIG, 0x00, WORD, 0x052E }, { MIU_DIG, 0x00, WORD, 0x002E },
		{ MIU_DIG, 0x00, WORD, 0x032E }, { MIU_DIG, 0x00, WORD, 0x002E },
		{ MIU_DIG, 0x03, WORD, 0x1430 },
	};
	static const struct setting leave[] = {
		{ MIU_ANA, 0x2A, WORD, 0xC000 }, { MIU_ANA, 0x04, WORD, 0x003F },
		{ MIU_DIG, 0x03, WORD, 0x1430 }, { MIU_DIG, 0x00, WORD, 0x002C },
		{ MIU_DIG, 0x23, WORD, 0xFFFE }, { MIU_DIG, 0x00, WORD, 0x002E },
	};

	clients(0xFFFE, 0xFFFF);
	delay_ticks(TICKS_1MS);
	SETTINGS(refresh);
	delay_ticks(TICKS_1MS);
	w16(REG(MIU_DIG, 0x23), 0xFFFE);
	w16(REG(MIU_DIG, 0x00), 0x202E);
	delay_ticks(TICKS_1MS);
	rmw8(REG(MIU_DIG, 0x01) + 1, 0xF0, 0);
	SETTINGS(leave);
	delay_ticks(TICKS_1MS);
	w16(REG(MIU_DIG, 0x00), 0x032E);
	w16(REG(MIU_DIG, 0x00), 0x002E);
	delay_ticks(TICKS_1MS);
	w16(REG(MIU_DIG, 0x00), 0x000F);
	delay_ticks(TICKS_1MS);
	clients(0, 0);
	print("resuming\r\n");
	uart_drain();
	jump_arm(r16(REG(PM_CLKGEN, 0x3B)) |
		 (uint32_t)r16(REG(PM_CLKGEN, 0x3C)) << 16);
}

#else

int resume_wanted(void)
{
	return 0;
}

void __attribute__((noreturn)) resume(void)
{
	halt("resume");
}

#endif

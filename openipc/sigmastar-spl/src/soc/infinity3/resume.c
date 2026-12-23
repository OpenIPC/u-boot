/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#if CFG_RESUME

#define RESUME_MARK	REG(PM_CLKGEN, 0x12)
#define RESUME_MAGIC	0xBABE
#define RESUME_LO	REG(PM_CLKGEN, 0x3B)
#define RESUME_HI	REG(PM_CLKGEN, 0x3C)

int resume_wanted(void)
{
	uint16_t mark = r16(RESUME_MARK);

	if (mark != RESUME_MAGIC)
		return mark & 0xFF;
	rmw16(REG(PM_USB_CTRL, 0x04), 0, 1);
	w16(RESUME_MARK, 0);
	w8(REG(PM_CLKGEN, 0x37), 0);
	rmw16(REG(PM_CLKGEN, 0x1C), 0x000C, 0);
	if (!(r16(REG(PM_CLKGEN, 0x09)) & 0x8000))
		return 1;
	rmw16(REG(PM_CLKGEN, 0x22), 0x7C00, 0);
	rmw16(REG(PM_CLKGEN, 0x09), 0x8000, 0);
	return 0;
}

static void masks(uint16_t first, uint16_t others)
{
	unsigned int i;

	w16(REG(MIU_DIG, 0x23), first);
	for (i = 0x33; i <= 0x53; i += 0x10)
		w16(REG(MIU_DIG, i), others);
	w16(REG(MIU_ANA2, 0x03), others);
	w16(REG(MIU_ANA2, 0x13), others);
}

static void refresh_enter(void)
{
	static const uint16_t commands[] = { 0x002F, 0x052E, 0x002E, 0x032E, 0x002E };
	uint32_t pause = CFG_DDR_SET == 3 ? 10 * TICKS_1US : TICKS_1MS;
	unsigned int i;

	masks(0xFFFE, 0xFFFF);
	delay_ticks(pause);
	w16(REG(MIU_DIG, 0x0C), 0x0400);
	for (i = 0; i < ARRAY_SIZE(commands); i++)
		w16(REG(MIU_DIG, 0x00), commands[i]);
	w16(REG(MIU_DIG, 0x03), 0x1430);
	delay_ticks(pause);
	w16(REG(MIU_DIG, 0x23), 0xFFFE);
	w16(REG(MIU_DIG, 0x00), 0x202E);
	delay_ticks(pause);
	if (CFG_DDR_SET == 3) {
		rmw8(REG(MIU_DIG, 0x01) + 1, 0, 0xF0);
		rmw16(REG(MIU_DIG, 0x00), 0, 0x0018);
		w16(REG(MIU_ANA, 0x2A), 0xC070);
		w16(REG(MIU_ANA, 0x04), 0);
	}
}

static void refresh_leave(void)
{
	uint32_t pause = CFG_DDR_SET == 3 ? 10 * TICKS_1US : TICKS_1MS;
	uint32_t settle = CFG_DDR_SET == 3 ? TICKS_100US : TICKS_1MS;

	rmw8(REG(MIU_DIG, 0x01) + 1, 0xF0, 0);
	w16(REG(MIU_ANA, 0x2A), 0xC000);
	w16(REG(MIU_ANA, 0x04), 0x003F);
	w16(REG(MIU_DIG, 0x03), 0x1430);
	w16(REG(MIU_DIG, 0x00), 0x002C);
	w16(REG(MIU_DIG, 0x23), 0xFFFE);
	w16(REG(MIU_DIG, 0x00), 0x002E);
	delay_ticks(pause);
	w16(REG(MIU_DIG, 0x00), 0x032E);
	w16(REG(MIU_DIG, 0x00), 0x002E);
	delay_ticks(settle);
	w16(REG(MIU_DIG, 0x00), CFG_DDR_SET == 3 ? 0x001F : 0x000F);
	delay_ticks(settle);
	masks(0, 0);
}

void resume_leave(void)
{
	refresh_enter();
	refresh_leave();
	ddr_open();
	soc_analog_trim();
	print("back to the kernel\r\n");
	uart_drain();
	jump_arm(r16(RESUME_LO) | (uint32_t)r16(RESUME_HI) << 16);
}

#else

int resume_wanted(void)
{
	return 0;
}

void resume_leave(void)
{
}

#endif

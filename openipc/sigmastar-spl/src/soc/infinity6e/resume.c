/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#if CFG_RESUME || CFG_USB_RESUME

#define DIG(n)		REG(MIU_DIG, n)
#define ANA(n)		REG(MIU_ANA, n)
#define USB_ENTRY	REG(0x1524, 0x2F)

struct mark {
	uint32_t magic[2], entry, reserved, version, valid;
};

static void command(uint8_t cmd)
{
	uint32_t hi = DIG(0x00) + 1;

	rmw8(hi, 0x1E, cmd);
	rmw8(hi, 1, 0);
	rmw8(hi, 0, 1);
	rmw8(hi, 1, 0);
}

static void refresh_leave(void)
{
	uint32_t lo = DIG(0x00), hi = lo + 1;

	w16(DIG(0x70), 0);
	w16(DIG(0x23), 0xFFFE);
	w16(DIG(0x33), 0xFFFF);
	w16(DIG(0x43), 0xFFFF);
	w16(DIG(0x53), 0xFFFF);
	w16(REG(MIU_ANA2, 0x73), 0x00FE);
	delay_ticks(TICKS_100US);
	w16(DIG(0x0C), 0x0400);
	rmw8(lo, 0x30, 0x20);
	command(4);
	command(2);
	delay_ticks(TICKS_1US);
	w16(lo, 0x202E);
	delay_ticks(TICKS_1US);
	rmw8(ANA(0x00), 0x10, 0);
	delay_ticks(TICKS_1US);
	rmw8(DIG(0x01) + 1, 0xF0, 0);
	rmw8(ANA(0x2A), 0x70, 0);
	rmw8(ANA(0x04), 0, 0x3F);
	w16(ANA(0x0F), 0x05);
	w16(ANA(0x0F), 0x0F);
	w16(ANA(0x0F), 0x05);
	rmw8(hi, 0x20, 0);
	w16(REG(MIU_ANA2, 0x73), 0x00FE);
	command(2);
	rmw8(lo, 0x30, 0);
	delay_ticks(TICKS_1US);
	w16(DIG(0x0F), 0x8C08);
	w16(DIG(0x23), 0);
	w16(DIG(0x33), 0);
	w16(DIG(0x43), 0);
	w16(REG(MIU_ANA2, 0x73), 0);
}

static uint32_t dram_mark(void)
{
	const volatile struct mark *m = (const volatile struct mark *)DRAM_BASE;
	uint32_t entry = m->entry;

	if (m->valid != 0x5A5A55AA || m->magic[0] != 0x5F474953 ||
	    m->magic[1] != 0x00525453 || m->version != 1)
		return 0;
	return entry;
}

static uint32_t usb_mark(void)
{
	uint32_t entry = r16(USB_ENTRY);

	entry |= (uint32_t)r16(USB_ENTRY + 0x40) << 16;
	w16(USB_ENTRY, 0);
	w16(USB_ENTRY + 0x40, 0);
	return entry >> 28 == DRAM_BASE >> 28 ? entry : 0;
}

void resume_check(void)
{
	uint32_t entry = CFG_USB_RESUME ? usb_mark() : 0;

	if (CFG_RESUME && !entry)
		entry = dram_mark();
	if (!entry)
		return;
	refresh_leave();
	print("resume at ");
	print_hex(entry, 8);
	print("\r\n");
	uart_drain();
	jump_arm(entry);
}

#else

void resume_check(void)
{
}

#endif

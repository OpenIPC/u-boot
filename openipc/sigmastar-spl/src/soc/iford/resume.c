/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define RTC_TRIES	100
#define RTC_ROUNDS	21
#define RESUME_FAILED	0x79

#define MARK_MAGIC0	0x5F474953
#define MARK_MAGIC1	0x00525453
#define MARK_VALID	0x5A5A55AA

#define POWER		REG(EMI, 0x00)
#define POWER_HIGH	(POWER + 1)
#define MODE		REG(EMI, 0x03)
#define MR_HIGH		(REG(DDR_CTL, 0x10) + 1)
#define PHY(n)		REG(DDR_PHY, n)
#define LP4		(CFG_DRAM == 5)

struct mark {
	uint32_t magic[2], entry, reserved[2], version, valid;
};


static void bus_lock(uint16_t top, uint16_t bus)
{
	unsigned int i;

	w16(REG(0x1610, 0x3D), top);
	for (i = 0; i < 3; i++)
		w16(REG(0x1650 + i, 0x6B), bus);
}

static void masters(const uint8_t *order, uint16_t mode, uint16_t hold)
{
	static const uint8_t at[][2] = { { 0x14, 0 }, { 0x44, 0 }, { 0x13, 1 }, { 0x43, 1 } };
	unsigned int i, n;

	bus_lock(1, 0x300);
	for (i = 0; i < 7; i++)
		w16(REG(0x1610, order[i]), mode);
	w16(REG(0x1610, 0x1F), 1);
	w16(REG(0x1610, 0x3F), 1);
	for (i = 0; i < ARRAY_SIZE(at); i++)
		for (n = 0; n < 3; n++)
			w16(REG(0x1650 + n, at[i][0]), at[i][1] ? 0x17 : hold);
	bus_lock(0, 0x100);
}

static void command(uint8_t kind)
{
	rmw8(POWER_HIGH, 0x1E, kind);
	rmw8(POWER_HIGH, 1, 0);
	rmw8(POWER_HIGH, 0, 1);
	rmw8(POWER_HIGH, 1, 0);
}

/* the DRAM leaves self-refresh, after the training */
void resume_dram(void)
{
	static const uint8_t stop[] = { 0x00, 0x01, 0x02, 0x20, 0x21, 0x22, 0x42 };
	static const uint8_t go[] = { 0x00, 0x01, 0x02, 0x42, 0x20, 0x21, 0x22 };
	uint16_t delays;

	masters(stop, 0x2B20, 0xFFFF);
	delay_ticks(TICKS_100US);
	w16(MODE, LP4 ? 0x5000 : 0x1000);
	rmw8(MR_HIGH, 0x80, 0);
	w16(REG(EMI, 0x0C), 0x0400);
	rmw8(POWER, 0x30, 0x20);
	command(4);
	command(2);
	delay_ticks(TICKS_1US);
	w16(POWER, 0x202E);
	if (LP4)
		rmw8(POWER, 2, 0);
	delay_ticks(TICKS_1US);

	bus_lock(1, 0x300);
	delays = r16(PHY(0x0D));
	if (LP4) {
		w16(PHY(0x0D), 0);
		w16(PHY(0x25), 0);
		w16(REG(DDR_PHASE, 0x54), 0);
	}
	w16(PHY(0x7F), 0);
	delay_ticks(10 * TICKS_1US);
	if (LP4) {
		rmw8(PHY(0x04), 0, 5);
	} else {
		rmw8(PHY(0x00), 0, 8);
		rmw8(PHY(0x0C) + 1, 0, 0x20);
		rmw8(PHY(0x00), 0x10, 0);
		rmw8(PHY(0x00) + 1, 0x60, 0);
		rmw8(PHY(0x0C) + 1, 0x40, 0);
		rmw8(PHY(0x5A), 0x3F, 0);
		rmw8(PHY(0x04), 0, 6);
	}
	delay_ticks(10 * TICKS_1US);
	rmw8(PHY(0x2A), 0x70, 0);
	delay_ticks(TICKS_1US);
	w16(PHY(0x0F), 0x5);
	w16(PHY(0x0F), 0xF);
	w16(PHY(0x0F), 0x5);
	w16(PHY(0x7F), 0x77);
	if (LP4) {
		w16(PHY(0x25), 0x0C0A);
		w16(PHY(0x0D), 0x8AAA);
		w16(REG(DDR_PHASE, 0x54), 1);
	}
	w16(PHY(0x0D), delays);
	delay_ticks(TICKS_1US);

	if (LP4)
		rmw8(POWER, 0, 2);
	rmw8(POWER_HIGH, 0x20, 0);
	w16(REG(MIU_ANA2, 0x73), 0);
	rmw8(POWER, 0x30, 0);
	rmw8(MR_HIGH, 0x80, 0);
	command(2);
	delay_ticks(TICKS_1US);
	rmw8(MR_HIGH, 0, 0x80);
	rmw8(POWER, LP4 ? 0 : 0x10, LP4 ? 0x10 : 0);
	delay_ticks(TICKS_1US);
	w16(MODE, LP4 ? 0x4000 : 0);
	masters(go, 0x2A20, 0);
	bus_lock(1, 0x300);
}

static int rtc_busy_is(int busy)
{
	unsigned int i;

	for (i = 1; (r8(REG(PM_RTC, 0x31)) & 1) != busy; i++) {
		if (i == RTC_TRIES)
			return 0;
		delay_ticks(TICKS_100US);
	}
	return 1;
}

/* clears the wake-up mark, or the next start would try again; its source stays */
static void rtc_forget(void)
{
	unsigned int i;

	rmw16(REG(PM_RTC, 0x00), 0, 0x0400);
	w16(REG(PM_RTC, 0x04), r16(REG(PM_RTC, 0x42)) & 0xF);
	w16(REG(PM_RTC, 0x33), 0x62);
	w16(REG(PM_RTC, 0x34), 0);
	for (i = 1; i <= RTC_ROUNDS; i++) {
		w8(REG(PM_RTC, 0x32), 1);
		if (!rtc_busy_is(0))
			continue;
		if (i > 1)
			rmw8(REG(PM_RTC, 0x35), 0, 1);
		w8(REG(PM_RTC, 0x30), 1);
		if (!rtc_busy_is(1))
			continue;
		w8(REG(PM_RTC, 0x32), 1);
		if (!rtc_busy_is(0))
			continue;
		if (i > 1 && r8(REG(PM_RTC, 0x35)) & 1)
			rmw8(REG(PM_RTC, 0x35), 1, 0);
		break;
	}
	rmw16(REG(PM_RTC, 0x00), 0x0400, 0);
	w8(REG(PM_SLEEP, 0x2E), RESUME_FAILED);
}

void resume_jump(void)
{
	volatile struct mark *m = (volatile struct mark *)DRAM_BASE;
	uint32_t entry = m->entry;

	if (m->magic[0] != MARK_MAGIC0 || m->magic[1] != MARK_MAGIC1 ||
	    m->version != 1 || m->valid != MARK_VALID || !entry) {
		rtc_forget();
		halt("nothing to resume in DRAM");
	}
	m->valid = 0;
	print("resume at ");
	print_hex(entry, 8);
	print("\r\n");
	uart_drain();
	entry = monitor_install(entry, 0);
	soc_usb_idle();
	jump_arm(entry);
}

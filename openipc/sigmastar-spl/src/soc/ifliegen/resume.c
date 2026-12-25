/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define RTC_MARK	0xCBA0
#define RTC_TRIES	100
#define RTC_ROUNDS	21

#define MARK_MAGIC0	0x5F474953
#define MARK_MAGIC1	0x00525453
#define MARK_VALID	0x5A5A55AA
#define IMI_BASE	0xA0000000u
#define BDMA(n)		REG(BDMA0, n)
#define BDMA_CRC	0x0340
#define BDMA_LIMIT	(1000 * TICKS_1MS)

struct mark {
	uint32_t magic[2], entry, reserved[2], version, valid, crc;
	uint32_t at, at_high, len, len_high;
};

int resume_wanted(void)
{
	return !(r16(REG(WDT, 0x02)) & 1) &&
	       (r16(REG(PM_RTC, 0x42)) & 0xFFF0) == RTC_MARK;
}

#if CFG_RESUME

static int rtc_busy_is(int busy)
{
	unsigned int i;

	for (i = 0; i < RTC_TRIES; i++) {
		if ((r8(REG(PM_RTC, 0x31)) & 1) == busy)
			return 1;
		delay_ticks(TICKS_100US);
	}
	return 0;
}

/* tells the always-on domain that the wake-up was seen: clears its mark, keeps the source */
void resume_ack(void)
{
	unsigned int i;

	w16(REG(PM_RTC, 0x00), 0x0400);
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
	w16(REG(PM_RTC, 0x00), 0);
}

void resume_dram(void)
{
	w16(REG(MIU_DIG, 0x70), 0);
	w16(REG(MIU_DIG, 0x23), 0xFFFE);
	w16(REG(MIU_DIG, 0x33), 0xFFFF);
	w16(REG(MIU_DIG, 0x43), 0xFFFF);
	w16(REG(MIU_DIG, 0x53), 0xFFFF);
	w16(REG(MIU_ANA2, 0x73), 0x00FE);
	ddr_clients(0);
	delay_ticks(20 * TICKS_1US);
	dram_wake();
	w16(REG(MIU_DIG, 0x0F), 0x8C08);
	ddr_clients(1);
	qos_levels();
}

static uint32_t dma_crc(const struct mark *m)
{
	static const uint8_t zero[] = { 0x03, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x1A, 0x1B };
	uint32_t start;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(zero); i++)
		w16(BDMA(zero[i]), 0);
	w16(BDMA(0x01), 0x001C);
	w16(BDMA(0x02), BDMA_CRC);
	w16(BDMA(0x03), (m->at_high ? m->at_high < 16 : m->at >= IMI_BASE) ? 0x1000 : 0);
	w16(BDMA(0x04), m->at);
	w16(BDMA(0x05), m->at >> 16);
	w16(BDMA(0x1A), m->at_high & 0xF);
	w16(BDMA(0x06), 0);
	w16(BDMA(0x07), 0);
	w16(BDMA(0x1B), 0);
	w16(BDMA(0x08), m->len);
	w16(BDMA(0x09), m->len >> 16);
	w16(BDMA(0x0A), 0x1DB7);
	w16(BDMA(0x0B), 0x04C1);
	w16(BDMA(0x0C), 0xFFFF);
	w16(BDMA(0x0D), 0xFFFF);
	w16(BDMA(0x00), 1);
	start = ticks();
	while (!(r16(BDMA(0x01)) & 8))
		if (ticks() - start > BDMA_LIMIT)
			return ~m->crc;
	return r16(BDMA(0x0C)) | (uint32_t)r16(BDMA(0x0D)) << 16;
}

/* the mark in the RTC outlives a power cut, the DRAM does not */
static void __attribute__((noreturn)) start_over(const char *why)
{
	print(why);
	print(", starting over\r\n");
	uart_drain();
	rmw16(PM_POR, 0, 1);
	rmw16(WDT_CLEAR, 0, 1);
	if (r16(CHIP_REVISION) >> 8 <= 1) {
		rmw16(FLASH_RESET, 0, 2);
		rmw16(FLASH_RESET, 4, 0);
		rmw16(FLASH_RESET, 0, 8);
	}
	delay_ticks(15 * TICKS_1MS);
	w8(CHIP_RESET, CHIP_RESET_KEY);
	delay_ticks(100 * TICKS_1MS);
	halt("no reset");
}

void resume_jump(void)
{
	volatile struct mark *m = (volatile struct mark *)DRAM_BASE;
	struct mark now = *m;

	if (now.magic[0] != MARK_MAGIC0 || now.magic[1] != MARK_MAGIC1 ||
	    now.version != 1 || now.valid != MARK_VALID)
		start_over("nothing to resume in DRAM");
	if ((now.len | now.len_high) && dma_crc(&now) != now.crc)
		start_over("the suspended system is damaged");
	m->valid = 0;
	leave_marks();
	print("resume at ");
	print_hex(now.entry, 8);
	print("\r\n");
	uart_drain();
	((void (*)(uint32_t, uint32_t, uint32_t, uint32_t))now.entry)(0, 0, 0, 0);
	halt("the suspended system came back");
}

#endif

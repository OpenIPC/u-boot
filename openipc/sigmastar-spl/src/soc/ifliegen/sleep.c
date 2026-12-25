/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Puts the DRAM into self-refresh and lets the power go. Runs as a copy in the SRAM, so it
 * has to stay within its sections. */
#include "monitor.h"

#define SLEEP		__attribute__((section(".sleep.text")))
#define SLEEP_DATA	__attribute__((section(".sleep.data")))

#define PROGRESS	REG(0x1004, 0x00)
#define MIU_TYPE	REG(MIU_DIG, 0x01)
#define DDR2		2
#define DDR3		3
#define BDMA(n)		REG(BDMA0, n)
#define BDMA_CRC	0x0340
#define PHY_TRIM	REG(0x001E, 0x01)
#define POWER_KEY_AT	REG(CHIPTOP, 0x48)
#define POWER_KEY	REG(0x103E, 0x09)
#define POWER_KEY_2	REG(0x103E, 0x35)

struct crc_range {
	uint32_t at, at_high, len, len_high;
};

struct write {
	uint16_t bank, reg, v;
};

struct change {
	uint16_t bank;
	uint8_t reg, high, clr, set;
};

static const struct write clients_off[] SLEEP_DATA = {
	{ 0x1650, 0x14, 0xFF9F }, { 0x1651, 0x14, 0xFFFF }, { 0x1652, 0x14, 0xFFFF },
	{ 0x1650, 0x44, 0xFF9F }, { 0x1651, 0x44, 0xFFFF }, { 0x1652, 0x44, 0xFFFF },
	{ 0x1650, 0x13, 0x17 }, { 0x1651, 0x13, 0x17 }, { 0x1652, 0x13, 0x17 },
	{ 0x1650, 0x43, 0x17 }, { 0x1651, 0x43, 0x17 }, { 0x1652, 0x43, 0x17 },
	{ 0x1610, 0x00, 0x2A20 }, { 0x1610, 0x01, 0x2B20 }, { 0x1610, 0x02, 0x2A20 },
	{ 0x1610, 0x40, 0x2B20 }, { 0x1610, 0x20, 0x2A20 }, { 0x1610, 0x21, 0x2B20 },
	{ 0x1610, 0x22, 0x2A20 }, { 0x1610, 0x23, 0x2B20 }, { 0x1610, 0x1F, 1 },
};

static const struct write all_off[] SLEEP_DATA = {
	{ MIU_DIG, 0x70, 0 },
	{ MIU_DIG, 0x23, 0xFFFE }, { MIU_DIG, 0x33, 0xFFFF },
	{ MIU_DIG, 0x43, 0xFFFF }, { MIU_DIG, 0x53, 0xFFFF },
	{ MIU_ANA2, 0x73, 0x00FE }, { MIU_ANA2, 0x71, 0 },
	{ 0x1650, 0x14, 0xFFFF }, { 0x1651, 0x14, 0xFFFF }, { 0x1652, 0x14, 0xFFFF },
	{ 0x1650, 0x44, 0xFFFF }, { 0x1651, 0x44, 0xFFFF }, { 0x1652, 0x44, 0xFFFF },
	{ 0x1650, 0x13, 0x17 }, { 0x1651, 0x13, 0x17 }, { 0x1652, 0x13, 0x17 },
	{ 0x1650, 0x43, 0x17 }, { 0x1651, 0x43, 0x17 }, { 0x1652, 0x43, 0x17 },
	{ MIU_DIG, 0x23, 0xFFFF }, { MIU_DIG, 0x33, 0xFFFF },
	{ MIU_DIG, 0x43, 0xFFFF }, { MIU_DIG, 0x53, 0xFFFF },
	{ MIU_ANA2, 0x03, 0xFFFF }, { MIU_ANA2, 0x13, 0xFFFF }, { MIU_ANA2, 0x73, 0xFFFF },
	{ MIU_DIG, 0x0F, 0x8C08 },
	{ 0x1610, 0x10, 2 }, { 0x1610, 0x30, 2 }, { 0x1611, 0x00, 2 }, { 0x1611, 0x02, 8 },
	{ 0x1610, 0x00, 0x2B20 }, { 0x1610, 0x01, 0x2B20 }, { 0x1610, 0x02, 0x2B20 },
	{ 0x1610, 0x40, 0x2B20 }, { 0x1610, 0x42, 0x2B20 }, { 0x1610, 0x20, 0x2B20 },
	{ 0x1610, 0x21, 0x2B20 }, { 0x1610, 0x22, 0x2B20 }, { 0x1610, 0x23, 0x2B20 },
	{ 0x1610, 0x1F, 1 },
};

/* precharge, refresh and enter self-refresh by hand, with the controller's commands stopped */
static const struct change commands[] SLEEP_DATA = {
	{ MIU_DIG, 0x00, 0, 0x30, 0x20 },
	{ MIU_DIG, 0x00, 1, 0x1E, 0x04 }, { MIU_DIG, 0x00, 1, 1, 0 },
	{ MIU_DIG, 0x00, 1, 0, 1 }, { MIU_DIG, 0x00, 1, 1, 0 },
	{ MIU_DIG, 0x00, 1, 0x1E, 0x02 }, { MIU_DIG, 0x00, 1, 1, 0 },
	{ MIU_DIG, 0x00, 1, 0, 1 }, { MIU_DIG, 0x00, 1, 1, 0 },
};

static const struct change phy_off[] SLEEP_DATA = {
	{ MIU_DIG, 0x01, 1, 0, 0xF0 },
	{ MIU_ANA, 0x00, 0, 0, 0x08 }, { MIU_ANA, 0x00, 0, 0, 0x10 }, { MIU_ANA, 0x00, 1, 0, 0x60 },
	{ MIU_ANA, 0x3E, 1, 0, 0xFF }, { MIU_ANA, 0x0C, 1, 0, 0x20 },
};

static const struct change phy_off_trim[] SLEEP_DATA = {
	{ MIU_ANA, 0x0C, 1, 0, 0x60 },
};

static const struct change pll_off[] SLEEP_DATA = {
	{ MIU_ANA, 0x2A, 0, 0, 0x70 }, { MIU_ANA, 0x04, 0, 0x3F, 0 },
	{ 0x1020, 0x7D, 0, 0x01, 0 }, { 0x1038, 0x17, 0, 0x10, 0 }, { 0x1038, 0x01, 0, 0x10, 0 },
	{ 0x1022, 0x01, 0, 0x80, 0 }, { 0x1020, 0x7C, 0, 0x01, 0 },
	{ MIU_ANA, 0x45, 1, 0, 0x02 }, { MIU_ANA, 0x19, 1, 0, 0x40 }, { MIU_ANA, 0x19, 1, 0, 0x80 },
	{ MIU_ANA, 0x3F, 0, 0, 0x1F }, { MIU_ANA, 0x49, 0, 0, 0xFF },
};

#define WRITE(list)	write_all(list, ARRAY_SIZE(list))
#define CHANGE(list)	change_all(list, ARRAY_SIZE(list))

static void SLEEP write_all(const struct write *w, unsigned int n)
{
	for (; n--; w++)
		w16(REG(w->bank, w->reg), w->v);
}

static void SLEEP change_all(const struct change *c, unsigned int n)
{
	for (; n--; c++)
		rmw8(REG(c->bank, c->reg) + c->high, c->clr, c->set);
}

static void SLEEP delay(uint32_t us)
{
	uint32_t start = timer();

	while (timer() - start < us * SOC_ARCH_TIMER)
		;
}

/* the loader compares it before it goes back to the suspended system */
static uint32_t SLEEP crc(uint32_t at, uint32_t at_high, uint32_t len)
{
	w16(BDMA(0x01), 0x001C);
	w16(BDMA(0x02), BDMA_CRC);
	w16(BDMA(0x03), 0);
	w16(BDMA(0x04), at);
	w16(BDMA(0x05), at >> 16);
	w16(BDMA(0x1A), at_high & 0xF);
	w16(BDMA(0x06), 0);
	w16(BDMA(0x07), 0);
	w16(BDMA(0x1B), 0);
	w16(BDMA(0x08), len);
	w16(BDMA(0x09), len >> 16);
	w16(BDMA(0x0A), 0x1DB7);
	w16(BDMA(0x0B), 0x04C1);
	w16(BDMA(0x0C), 0xFFFF);
	w16(BDMA(0x0D), 0xFFFF);
	w16(BDMA(0x00), 1);
	while (!(r16(BDMA(0x01)) & 8))
		;
	return r16(BDMA(0x0C)) | (uint32_t)r16(BDMA(0x0D)) << 16;
}

static void SLEEP self_refresh(void)
{
	WRITE(all_off);
	delay(20);
	w16(REG(MIU_DIG, 0x0C), 0x0400);
	CHANGE(commands);
	delay(1);
	w16(REG(MIU_DIG, 0x00), 0x202E);
	delay(1);
}

/* the monitor jumps to the start of the copy */
void __attribute__((noreturn, section(".sleep.first"))) power_down(void)
{
	volatile struct crc_range *c = (volatile struct crc_range *)(DRAM + 0x20);
	uint32_t type, key;

	w16(PROGRESS, 0xA001);
	WRITE(clients_off);
	w16(PROGRESS, 0xA002);
	if (c->len | c->len_high) {
		if (c->len_high) {
			c->len = ~0u;
			c->len_high = 0;
		}
		w32(DRAM + 0x1C, crc(c->at, c->at_high, c->len));
		asm volatile("dsb");
	}
	w16(PROGRESS, 0xA003);
	type = r16(MIU_TYPE) & 3;
	if (type == DDR2 || type == DDR3)
		self_refresh();
	CHANGE(phy_off);
	if (r16(PHY_TRIM) >> 8)
		CHANGE(phy_off_trim);
	CHANGE(pll_off);
	w16(PROGRESS, 0xA004);
	key = (r16(POWER_KEY_AT) & 0x18) == 8 ? POWER_KEY_2 : POWER_KEY;
	w16(key, 0x0A5A);
	delay(1);
	w16(key, 0x0A58);
	w16(PROGRESS, 0xA005);
	for (;;)
		;
}

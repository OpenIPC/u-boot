/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"
#include "uart.h"

#define UART_TRIES	256
#define IMI_BASE	0xA0000000u

uint16_t efuse(unsigned int reg, unsigned int hi, unsigned int lo)
{
	uint32_t v = r16(REG(EFUSE, reg));

	if (hi > 15)
		v |= (uint32_t)r16(REG(EFUSE, reg + 1)) << 16;
	return v >> lo & ((1u << (hi - lo + 1)) - 1);
}

int efuse_bit(unsigned int reg, unsigned int bit)
{
	return r16(REG(EFUSE, reg)) >> bit & 1;
}

void uart_init(void)
{
	unsigned int i;

	for (i = 0; i < UART_TRIES; i++)
		if (r8(UART(UART_LSR)) & 0x40)
			break;
	w8(REG(CLKGEN, 0x31), 0);
	rmw16(REG(PM_SLEEP, 0x09), 0x0800, 0);
	w16(REG(CHIPTOP, 0x53), 0x3210);
	rmw8(UART(UART_SRR), 1, 0);
	rmw8(UART(UART_SRR), 0, 1);
	w8(UART(UART_IER), 0);
	rmw8(UART(UART_MCR), 0, 0x10);
	for (i = 0; i < UART_TRIES; i++)
		if (!(r8(UART(UART_USR)) & 1))
			break;
	if (i < UART_TRIES) {
		rmw8(UART(UART_LCR), 0, 0x80);
		w8(UART(UART_THR), 0x5E);
		w8(UART(UART_IER), 0);
		rmw8(UART(UART_LCR), 0x80, 0);
	} else {
		post(0x0BF1);
	}
	w8(UART(UART_LCR), 3);
	rmw8(UART(UART_MCR), 0x10, 0);
	w8(UART(UART_FCR), 7);
	w16(REG(CHIPTOP, 0x53), 0x3012);
	rmw16(REG(PM_SLEEP, 0x09), 0, 0x0800);
}

static const struct {
	uint16_t straps, part;
} parts[] = {
	{ 0x0423, 0x1001 }, { 0x0421, 0x1002 }, { 0x0411, 0x1003 },
	{ 0x0290, 6 }, { 0x0211, 4 }, { 0x0210, 7 }, { 0x0023, 1 },
	{ 0x0021, 2 }, { 0x0011, 3 }, { 0x0010, 5 }, { 0x0000, 8 },
};

/* a feature is fused off when its two bits differ */
static int off(uint16_t v, unsigned int at)
{
	v = v >> at & 3;
	return v == 1 || v == 2;
}

void soc_publish_part(void)
{
	uint16_t bond = r16(REG(CHIPTOP, 0x48));
	uint16_t fuses = r16(REG(CORNER, 0x70));
	uint16_t v = bond & 0x30, part = 0xFFFF;
	unsigned int i;

	for (i = 0; i < 4; i++)
		v |= off(fuses, 2 + 2 * i) << (6 + i);
	v |= off(fuses, 14) << 10 | efuse_bit(0x11, 8) << 11;
	for (i = 0; i < ARRAY_SIZE(parts); i++)
		if (parts[i].straps == (v | (bond & 3)))
			part = parts[i].part;
	w16(REG(MAILBOX, 0x0F), part);
	w16(REG(MAILBOX, 0x0E), v | (bond & 0xF));
}

void soc_reset_cause(void)
{
	if (r16(REG(WDT, 0x02)) & 1)
		print("Reset: watchdog\r\n");
	else if (r16(REG(PMPOR, 0x01)) & 1)
		print("Reset: software\r\n");
	else
		print("Reset: power-on\r\n");
}

void soc_clocks_init(void)
{
	w16(REG(0x1020, 0x11), 0xF0DF);
	w16(REG(0x1020, 0x10), 7);
	w8(REG(XTAL_ATOP, 0x09), 0);
	w8(REG(CPUPLL, 0x61), 0x37);
	w8(REG(CPUPLL, 0x60) + 1, 0x4B);
	w8(REG(CPUPLL, 0x60), 0xC6);
	w8(REG(CPUPLL, 0x62), 1);
	w8x2(REG(CPUPLL, 0x11), 0x0080);
	w8x2(REG(CPUPLL, 0x14), 0);
	w8x2(REG(CPUPLL, 0x12), 0x0088);
	w8(REG(UPLL0, 0x00), 0xC0);
	w8(REG(UPLL0, 0x07), 1);
	w16(REG(UPLL0, 0x02), 0x0110);
	w16(REG(UTMI0, 0x04), 0x0C2F);
	delay_ticks(2 * TICKS_100US);
	post(0xB002);
	w8(REG(CLKGEN, 0x01), 0x10);
	w8(REG(0x1020, 0x7C), 1);
	post(0xB012);
}

void miu_flush(void)
{
	w16(REG(L3BRIDGE, 0x05), 0x10);
	w16(REG(L3BRIDGE, 0x05), 0x11);
	if (wait_bit(REG(L3BRIDGE, 0x10), 0x1000, TICKS_1MS))
		print("MIU flush timed out\r\n");
}

void soc_flash_clocks(void)
{
	rmw16(REG(SOC_QSPI, 0x40), 0x10, 0);
	rmw16(REG(0x1007, 0x1A), 0, 1);
	rmw16(REG(0x1007, 0x34), 0, 1);
	rmw16(REG(SOC_QSPI, 0x67), 0, 0x4000);
	rmw16(REG(SOC_QSPI, 0x67), 0x8000, 0);
	rmw8(REG(SOC_QSPI, 0x0A), 0, 1);
	rmw8(REG(SOC_QSPI, 0x0A), 0, 2);
}

void soc_region_check(void)
{
	if (off(r16(REG(CORNER, 0x70)), 14))
		halt("part for another region");
}

void soc_disabled_check(void)
{
	uint16_t v = r16(REG(CORNER, 0x19));
	unsigned int at;

	if ((v & 3) == 1 || (v & 3) == 2)
		at = 0x1A;
	else if ((v & 3) == 3 && off(v, 8))
		at = 0x1C;
	else
		return;
	if (r16(REG(CORNER, at)) | r16(REG(CORNER, at + 1)))
		halt("part with disabled blocks");
}

static void put_field(uint32_t reg, unsigned int width, unsigned int shift, uint16_t v)
{
	uint16_t mask = ((1u << width) - 1) << shift;

	rmw16(reg, mask, v << shift & mask);
}

void soc_analog_trim(void)
{
	int ok = efuse_bit(0x41, 4);
	uint16_t v;

	put_field(REG(PM_SLEEP, 0x64), 5, 1, ok ? efuse(0x40, 4, 0) : 0);
	rmw16(REG(PM_SAR, 0x7F), 0, 1);
	rmw16(REG(PM_SLEEP, 0x64), 0, 1);

	w8(REG(CLKGEN, 0x31), 0);
	w8(REG(CLKGEN, 0x61), 0x04);
	w8(REG(CLKGEN, 0x61), 0x14);
	w8(REG(CLKGEN, 0x60), 0x10);
	rmw8(REG(CLKGEN, 0x6A), 0x80, 0);

	ok = efuse_bit(0x42, 8);
	v = ok ? efuse(0x42, 7, 4) : 2;
	put_field(REG(UTMI0, 0x14), 4, 5, ok ? efuse(0x42, 3, 0) : 0);
	put_field(REG(UTMI0, 0x17), 3, 0, v >> 1);
	put_field(REG(UTMI0, 0x16), 1, 15, v);

	v = efuse_bit(0x47, 5) ? efuse(0x47, 4, 3) : 0;
	put_field(REG(0x1538, 0x01), 2, 10, v);
	put_field(REG(0x153C, 0x01), 2, 10, v);

	ok = efuse_bit(0x47, 2);
	rmw16(REG(0x0031, 0x2E), 0, 7);
	put_field(REG(0x0033, 0x42), 5, 0, ok ? efuse(0x46, 4, 0) : 0);
	put_field(REG(0x0033, 0x42), 5, 8, ok ? efuse(0x46, 9, 5) : 0);
	put_field(REG(0x0033, 0x41), 4, 4, ok ? efuse(0x46, 13, 10) : 0);
	put_field(REG(0x0033, 0x40), 4, 0, ok ? efuse(0x46, 17, 14) : 0);
	rmw16(REG(0x0033, 0x30), 0, 4);
	rmw16(REG(0x0033, 0x34), 0, 0x8000);

	put_field(REG(TZMISC, 0x10), 2, 4, 1);
	rmw16(REG(MIU_DIG, 0x7F), 0, 0x0800);
}

void soc_audio_init(void)
{
	delay_ticks(TICKS_1MS / 2);
	w8(REG(0x1034, 0x00) + 1, 8);
	w8(REG(0x1034, 0x01) + 1, 8);
	w8x2(REG(0x1034, 0x03), 0);
}

void soc_watchdog(void)
{
	uint32_t n = CFG_WATCHDOG * 12000000u;

	w16(REG(WDT, 0x05), n >> 16);
	w16(REG(WDT, 0x04), n);
	w16(REG(WDT, 0x00), 1);
}

#if CFG_GPIO_TABLE

#define GPIO_END	0x4743465F
#define GPIO_START	0x5F464347

/* what the linker script keeps free of variables behind the image */
asm(".globl gpio_room\n.set gpio_room, 0x1000");

struct pad_reg {
	uint8_t pad, reg;
	uint16_t bank, mask, value;
};

struct gpio_table {
	uint8_t unused[16];
	uint32_t magic;
	uint16_t count;
	uint8_t unused2[10];
	struct pad_reg reg[];
};

static const struct gpio_table *gpio_table_at(uint32_t end)
{
	const struct gpio_table *t;

	if (*(const uint32_t *)(end + 12) != GPIO_END)
		return 0;
	t = (const struct gpio_table *)(end - *(const uint16_t *)(end + 10));
	return t->magic == GPIO_START ? t : 0;
}

static void pad_write(const struct pad_reg *r, uint16_t v)
{
	rmw16(REG(r->bank, r->reg), r->mask, v);
}

/* each pad: its output enable, its level, then any more registers of the same pad */
void soc_gpio_table(void)
{
	uint32_t end = IMI_BASE + *(const volatile uint16_t *)(IMI_BASE + 8) - 0x20;
	uint32_t key = r16(REG(CORNER, 0x70)) & 0x8000 ? 0x200 : 0x100;
	const struct gpio_table *t = gpio_table_at(end);
	const struct pad_reg *r, *more;
	unsigned int i;

	if (!t)
		t = gpio_table_at(end - key);
	if (!t)
		return;
	for (r = t->reg, i = 0; i < t->count; i++, r = more) {
		for (more = r + 2; more->pad == r->pad; more++)
			pad_write(more, more->value);
		pad_write(r, 0);
		pad_write(r + 1, r[1].value ? r[1].mask : 0);
	}
}

#endif

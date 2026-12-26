/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "uart.h"

#ifdef SOC_ARCH_TIMER

uint32_t ticks(void)
{
	uint32_t lo, hi;

	asm volatile("isb; mrrc p15, 0, %0, %1, c14" : "=r" (lo), "=r" (hi));
	return lo * (TICKS_1US / SOC_ARCH_TIMER);
}

#else

#define TIMER_LO	REG(0x0030, 0x14)
#define TIMER_HI	REG(0x0030, 0x15)

uint32_t ticks(void)
{
	uint32_t lo = r16(TIMER_LO);

	return lo | (uint32_t)r16(TIMER_HI) << 16;
}

#endif

__attribute__((noinline)) void delay_ticks(uint32_t n)
{
	uint32_t start = ticks();

	while (ticks() - start < n)
		;
}

#ifdef SOC_UART_DMA

#define FIFO_MODE()	(r8(REG(SOC_UART_DMA, 0x00)) & 2)

static void fifo_empty(void)
{
	while (!(r8(REG(SOC_UART_DMA, 0x1C)) & 1))
		;
}

#endif

void putch(char c)
{
#ifdef SOC_UART_DMA
	if (FIFO_MODE()) {
		w8(REG(SOC_UART_DMA, 0x17), c);
		fifo_empty();
		return;
	}
#endif
	while (!(r8(UART(UART_LSR)) & 0x20))
		;
	w8(UART(UART_THR), c);
}

void uart_drain(void)
{
#ifdef SOC_UART_DMA
	if (FIFO_MODE()) {
		fifo_empty();
		delay_ticks(2 * TICKS_1MS);
		return;
	}
#endif
	while (!(r8(UART(UART_LSR)) & 0x40))
		;
}

void print(const char *s)
{
	while (*s)
		putch(*s++);
}

void print_hex(uint32_t v, unsigned int digits)
{
	while (digits--)
		putch("0123456789abcdef"[v >> (digits << 2) & 0xF]);
}

void print_dec(uint32_t v)
{
	static const uint32_t units[] = {
		1000000000, 100000000, 10000000, 1000000, 100000, 10000, 1000, 100, 10, 1,
	};
	unsigned int i, digit, shown = 0;

	for (i = 0; i < ARRAY_SIZE(units); i++) {
		for (digit = 0; v >= units[i]; digit++)
			v -= units[i];
		shown |= digit;
		if (shown || i == ARRAY_SIZE(units) - 1)
			putch('0' + digit);
	}
}

static const char *kind;
static uint32_t mib;

void dram_kind(const char *name)
{
	kind = name;
}

void dram_mib(uint32_t size)
{
	mib = size;
}

void dram_show(const char *verdict)
{
	if (!kind && !mib)
		return;
	print("DRAM:  ");
	if (mib) {
		print_dec(mib);
		print(kind ? " MiB " : " MiB");
	}
	if (kind)
		print(kind);
	print(verdict);
	print("\r\n");
	kind = 0;
	mib = 0;
}

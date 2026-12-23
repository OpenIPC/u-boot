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
	if (FIFO_MODE())
		fifo_empty();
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

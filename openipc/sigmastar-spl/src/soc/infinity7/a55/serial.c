/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "a55.h"
#include "uart.h"

#define UART_TRIES	256
#define TX_EMPTY	0x40
#define PADS		REG(CHIPTOP, 0x53)
#define PAD_CLOCK	REG(PM_CLKGEN, 0x09)

void uart_init(void)
{
	unsigned int i;

	rmw8(REG(PM_CLKGEN, 0x30), 0, 0x10);
	for (i = 0; i < UART_TRIES; i++)
		if (r8(UART(UART_LSR)) & TX_EMPTY)
			break;
	w8(REG(CLKGEN, 0x31), 0);
	rmw16(PAD_CLOCK, 0x0800, 0);
	w16(PADS, 0x3210);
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
	}
	w8(UART(UART_LCR), 3);
	rmw8(UART(UART_MCR), 0x10, 0);
	w8(UART(UART_FCR), 7);
	w16(PADS, 0x3012);
	w16(REG(CHIPTOP, 0x54), 0x54);
	w16(REG(CHIPTOP, 0x59), 0x87);
	rmw16(PAD_CLOCK, 0, 0x0800);
}

void reset_cause(void)
{
	if (r16(REG(0x0030, 0x02)) & 1)
		print("Reset: watchdog\r\n");
	else if (r16(REG(0x0006, 0x01)) & 1)
		print("Reset: software\r\n");
	else
		print("Reset: power-on\r\n");
}

void soc_uart_progress(int at, uint32_t n)
{
	w16(REG(MAILBOX, at ? 0x02 : 0x01), n);
}

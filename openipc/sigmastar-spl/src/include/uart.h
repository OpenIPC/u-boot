/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef UART_H
#define UART_H

#include "regs.h"

#define UART(n)		REG(UART0, (n) << 1)
#define UART_THR	0
#define UART_IER	1
#define UART_FCR	2
#define UART_LCR	3
#define UART_MCR	4
#define UART_LSR	5
#define UART_USR	7
#define UART_SRR	14

#define UART_RX_READY()	(r8(UART(UART_LSR)) & 1)
#define UART_RX()	r8(UART(UART_THR))

#endif

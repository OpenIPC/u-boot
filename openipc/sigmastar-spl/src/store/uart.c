/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "uart.h"
#include "../../xz/xz_config.h"

#if CFG_UART_LOAD

#define TAB		'\t'
#define TABS		8
#define PROBE_TICKS	1200000

int uart_probe(void)
{
	unsigned int i, seen = 0;
	uint32_t start;

	for (i = 0; i < TABS; i++)
		putch('\b');
	start = ticks();
	do {
		if (UART_RX_READY() && UART_RX() == TAB && ++seen == TABS)
			return 1;
	} while (ticks() - start < PROBE_TICKS);
	print("\r\n");
	return 0;
}

void uart_wait_tabs(void)
{
	unsigned int seen = 0;

	print("send tabs, then U-Boot's uImage, to load it from the serial port\r\n");
	while (seen < TABS)
		if (UART_RX_READY() && UART_RX() == TAB)
			seen++;
}

static uint32_t kept;

static void receive(uint8_t *to, uint32_t len)
{
	uint32_t i;

	soc_uart_progress(0, len);
	for (i = 0; i < len; i++) {
		while (!UART_RX_READY())
			;
		to[i] = UART_RX();
		soc_uart_progress(1, i);
	}
}

/* the line does not rewind: what was read as the header is taken from there */
static int uart_read(const struct extent *e, uint32_t from, uint32_t to, uint32_t len)
{
	uint32_t n = kept < len ? kept : len;

	(void)e;
	if (from)
		return -1;
	if (to != HEADER_ADDR)
		memcpy((void *)to, (const void *)HEADER_ADDR, n);
	receive((uint8_t *)to + n, len - n);
	if (to == HEADER_ADDR && len > kept)
		kept = len;
	return 0;
}

static int line_init(void)
{
	xz_crc32_init();
	return 0;
}

const struct store uart_store = {
	.name = "serial",
	.init = line_init,
	.read = uart_read,
};

#endif

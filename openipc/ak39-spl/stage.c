// SPDX-License-Identifier: GPL-2.0+
/* AK391xEV330 first stage: checks the DDR, loads U-Boot from SPI NOR */

typedef unsigned int u32;

#define R(a)		(*(volatile u32 *)(a))

#define SYS		0x08000000
#define SYS_CLKGATE	(SYS + 0x1c)
#define SYS_RESET	(SYS + 0x20)
#define SYS_PINMUX1	(SYS + 0x74)
#define SYS_SPI_PARAM	(SYS + 0xb4)	/* these three: left by the header */
#define SYS_LOAD_LEN	(SYS + 0xbc)
#define SYS_LOAD_ADDR	(SYS + 0xc4)
#define SYS_PINMUX2	(SYS + 0xdc)

#define DDR_TIMING	0x21000008
#define DDR_TRAIN	0x21000024
#define TRAIN_START	(1 << 0)
#define TRAIN_DONE	(1 << 1)
#define TRAIN_ERROR	(1 << 2)

#define SPI0		0x20120000
#define SPI_CON		(SPI0 + 0x00)
#define SPI_STATUS	(SPI0 + 0x04)
#define SPI_COUNT	(SPI0 + 0x0c)
#define SPI_RX_L2	(SPI0 + 0x14)
#define SPI_TX		(SPI0 + 0x18)
#define SPI_DONE	(1 << 8)
#define CON_RX		(1 << 0)
#define CON_TX		(1 << 1)
#define CON_CS		(1 << 5)
#define CON_BASE	0x52
#define CON_WIRES	(3 << 16)

#define UART0		0x20130000

#define L2C		0x20140000
#define L2_DMA_ADDR	(L2C + 0x00)
#define L2_DMA_COUNT	(L2C + 0x40)	/* in 64-byte units */
#define L2_DMA_REQ	(L2C + 0x80)
#define L2_BUF_CON	(L2C + 0x88)
#define L2_BUF_CON2	(L2C + 0x8c)
#define L2_BUF_SRC	(L2C + 0x90)
#define L2_UART_TX	0x48001000

#define DDR		0x80000000
#define PATTERN		0x12345678

#define UBOOT_FLASH	0x1200
#define BLOCK		4096

#ifndef WAIT_READS
#define WAIT_READS	(1 << 22)
#endif

static void put_char(u32 c)
{
	R(L2_BUF_CON2) |= 1 << 16;
	R(L2_UART_TX) = c;
	R(L2_UART_TX + 0x3c) = 0;
	R(UART0) |= 1 << 28;
	R(UART0 + 4) = (R(UART0 + 4) & 0x3fe00000) | 1 << 16 | 1 << 4;
	while (R(UART0 + 8) & 0x1fff)
		;
}

static void put_string(const char *s)
{
	while (*s)
		put_char(*s++);
}

static void put_hex(u32 v)
{
	int shift;

	for (shift = 28; shift >= 0; shift -= 4) {
		u32 d = v >> shift & 15;

		put_char(d < 10 ? '0' + d : 'a' + d - 10);
	}
}

static void __attribute__((noreturn)) fail(const char *s)
{
	put_string(s);
	for (;;)
		;
}

static u32 wait_set(u32 reg, u32 mask)
{
	u32 n, v;

	for (n = 0; n < WAIT_READS; n++) {
		v = R(reg);
		if (v & mask)
			return v;
	}
	return 0;
}

static void hw_init(void)
{
	R(SYS_CLKGATE) &= ~(1 << 9);
	R(SYS_RESET) &= ~(1 << 9);
	R(L2_DMA_REQ) = 1;
	R(L2C + 0x84) = 0x30000000;
	R(L2_BUF_CON) = 0xffff00ff;
	R(L2_BUF_CON2) = 0xf0fc0000;

	R(SYS_PINMUX1) &= ~0xc;
	R(SYS_PINMUX1) |= 8;
	R(L2_BUF_CON2) |= 1 << 16;
	R(L2_BUF_CON2) |= 1 << 17;
	R(SYS_CLKGATE) &= ~(1 << 7);
	R(SYS_RESET) |= 1 << 7;
	R(SYS_RESET) &= ~(1 << 7);
	R(UART0) = 0x30200208;
	R(UART0 + 0xc) = 0;
}

static int ddr_trained(void)
{
	u32 v = wait_set(DDR_TRAIN, TRAIN_DONE);

	return v && !(v & TRAIN_ERROR);
}

static int ddr_retry(u32 sel, u32 delay)
{
	u32 v;

	R(DDR_TIMING) = (R(DDR_TIMING) & ~0x03fc0000) | delay << 18;
	R(DDR_TRAIN) = sel << 7 | TRAIN_START;
	if (!ddr_trained())
		return 0;
	R(DDR) = PATTERN;
	v = R(DDR);
	if (v == PATTERN)
		return 1;
	put_string("F2_");
	put_hex(v);
	put_string(" ");
	return 0;
}

static void ddr_check(void)
{
	static const unsigned char sel[] = { 1, 0, 2 };
	u32 round, i;

	if (ddr_trained()) {
		put_string("15A ");
		return;
	}
	put_string("F1_ ");
	for (round = 0; round < 3; round++) {
		for (i = 0; i < sizeof(sel); i++) {
			if (!ddr_retry(sel[i], 5))
				continue;
			put_char('0' + sel[i]);
			put_string("5B ");
			return;
		}
	}
	fail(" FL");
}

static void spi_wait(void)
{
	if (!wait_set(SPI_STATUS, SPI_DONE))
		fail("F3_ FL");
}

static void spi_send(u32 b)
{
	R(SPI_COUNT) = 1;
	R(SPI_TX) = b & 0xff;
	spi_wait();
}

static void l2_to_ddr(void)
{
	R(L2_BUF_CON) &= ~(1 << 8);
	R(L2_BUF_CON) |= 1 << 16;
}

static void read_block(u32 to)
{
	u32 n;

	R(SPI_COUNT) = BLOCK;
	l2_to_ddr();
	R(L2_DMA_COUNT) = BLOCK / 64;
	R(L2_DMA_ADDR) = to;
	R(L2_DMA_REQ) &= 0xfdff;
	R(L2_BUF_CON) |= 1;
	R(L2_DMA_REQ) |= 1 << 24;
	for (n = 0; R(L2_DMA_REQ) & 1 << 24; n++)
		if (n == WAIT_READS)
			fail("F4_ FL");
	R(L2_BUF_CON) &= ~1;
	spi_wait();
}

static void load(u32 from, u32 to, u32 len, u32 param)
{
	u32 n = param >> 8 & 15, mode = param >> 12 & 15;
	u32 opcode = mode == 1 ? 0x3b : mode == 2 ? 0x6b : 0x03;
	u32 end = to + len;

	R(SYS_PINMUX2) |= 0x3e03;
	R(SYS_PINMUX1) |= 1 << 25;

	R(SPI_CON) = CON_BASE | (param & 0xff) << 8;
	R(SPI_CON) &= ~CON_WIRES;
	R(SPI_CON) |= CON_CS | CON_TX;
	spi_send(opcode);
	while (n--)
		spi_send(from >> n * 8);
	if (opcode != 0x03)
		spi_send(0xff);
	R(SPI_CON) &= ~CON_TX;
	R(SPI_CON) |= mode << 16 | CON_RX;

	R(L2_BUF_CON) &= ~(1 << 16);
	l2_to_ddr();
	R(L2_BUF_SRC) &= ~(7 << 21);
	R(SPI_RX_L2) = 1;
	for (; to < end; to += BLOCK)
		read_block(to);
	R(L2_BUF_CON) &= ~(1 << 16);
	R(SPI_RX_L2) = 0;

	R(SPI_CON) &= ~(CON_WIRES | CON_CS | CON_RX);
	R(SPI_CON) |= CON_TX;
}

u32 stage_main(void)
{
	u32 param, len, to;

	hw_init();
	ddr_check();
	param = R(SYS_SPI_PARAM);
	len = R(SYS_LOAD_LEN);
	to = R(SYS_LOAD_ADDR);
	put_string("\n");
	load(UBOOT_FLASH, to, len, param);
	return to;
}

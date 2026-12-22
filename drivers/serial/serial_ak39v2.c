// SPDX-License-Identifier: GPL-2.0+
/*
 * Anyka AK3918AV130 UART0, non-DM: a FIFO UART with a data register. After
 * the vendor U-Boot's drivers/serial/ak_serialv2.c.
 */

#include <common.h>
#include <serial.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <asm/arch/anyka.h>
#include <linux/compiler.h>

#define UART_CFG		(AK_UART0_BASE + 0x00)
#define UART_RX_THRESH		(AK_UART0_BASE + 0x04)
#define UART_TX_THRESH		(AK_UART0_BASE + 0x08)
#define UART_DATA		(AK_UART0_BASE + 0x0c)
#define UART_BAUD		(AK_UART0_BASE + 0x14)
#define UART_STATUS		(AK_UART0_BASE + 0x18)
#define UART_INT_EN		(AK_UART0_BASE + 0x20)
#define UART_FIFO		(AK_UART0_BASE + 0x38)

#define CFG_ENABLE		(BIT(25) | BIT(26) | BIT(27))
#define RX_THRESH_EN		BIT(31)
#define STATUS_TX_FULL		BIT(2)
#define FIFO_RX_COUNT(v)	(((v) >> 16) & 0x3ff)

DECLARE_GLOBAL_DATA_PTR;

/* BAUD: clock / 16 / rate, whole part in 31:16, sixteenths in 3:0 */
static void ak_serial_setbrg(void)
{
	u32 div = DIV_ROUND_CLOSEST(ak_asic_clk(), gd->baudrate);

	clrsetbits_le32(UART_BAUD, 0xffff << 16 | 0xf,
			(div >> 4) << 16 | (div & 0xf));
}

static int ak_serial_init(void)
{
	clrbits_le32(AK_SYS_CLK_GATE, AK_CLK_UART0);
	clrsetbits_le32(AK_SYS_SHAREPIN_CFG(5), AK_AV100_UART0_PINS_CLR,
			AK_AV100_UART0_PINS);
	setbits_le32(AK_SYS_PAD_IE(1), BIT(19) | BIT(20));

	ak_serial_setbrg();
	writel(0, UART_TX_THRESH);
	writel(RX_THRESH_EN, UART_RX_THRESH);
	writel(0, UART_INT_EN);
	setbits_le32(UART_CFG, CFG_ENABLE);
	return 0;
}

static void ak_serial_putc(const char c)
{
	if (c == '\n')
		ak_serial_putc('\r');

	while (readl(UART_STATUS) & STATUS_TX_FULL)
		;
	writel((u8)c << 16, UART_DATA);
}

static int ak_serial_tstc(void)
{
	return FIFO_RX_COUNT(readl(UART_FIFO)) != 0;
}

static int ak_serial_getc(void)
{
	while (!ak_serial_tstc())
		;
	return readl(UART_DATA) & 0xff;
}

static struct serial_device ak_serial_device = {
	.name	= "ak_serial",
	.start	= ak_serial_init,
	.setbrg	= ak_serial_setbrg,
	.getc	= ak_serial_getc,
	.tstc	= ak_serial_tstc,
	.putc	= ak_serial_putc,
	.puts	= default_serial_puts,
};

void ak39_serial_initialize(void)
{
	serial_register(&ak_serial_device);
}

__weak struct serial_device *default_serial_console(void)
{
	return &ak_serial_device;
}

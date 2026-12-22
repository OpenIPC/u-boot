// SPDX-License-Identifier: GPL-2.0+
/*
 * SPI flash controller of the Anyka AK3918AV130, the transport under
 * ak_sflash.c. After the vendor U-Boot's drivers/spi/ak_sfcv2.c.
 */

#include <common.h>
#include <asm/io.h>
#include <asm/arch/anyka.h>
#include <linux/delay.h>
#include <linux/sizes.h>

#define SFC_FIFO_THRES		(AK_SPI0_BASE + 0x0c0)
#define SFC_STATUS		(AK_SPI0_BASE + 0x0d0)
#define SFC_INT_EN		(AK_SPI0_BASE + 0x0d4)
#define SFC_WORK_MODE		(AK_SPI0_BASE + 0x100)
#define SFC_CS_TIMING		(AK_SPI0_BASE + 0x104)
#define SFC_BAUD		(AK_SPI0_BASE + 0x108)
#define SFC_WAIT		(AK_SPI0_BASE + 0x10c)
#define SFC_RXDS2		(AK_SPI0_BASE + 0x11c)
#define SFC_XFER		(AK_SPI0_BASE + 0x180)
#define SFC_FIFO		(AK_SPI0_BASE + 0x184)
#define SFC_OPCODE		(AK_SPI0_BASE + 0x200)
#define SFC_ADDR		(AK_SPI0_BASE + 0x204)
#define SFC_MODE		(AK_SPI0_BASE + 0x208)
#define SFC_DATA		(AK_SPI0_BASE + 0x20c)
#define SFC_IFACE		(AK_SPI0_BASE + 0x220)
#define SFC_LENGTH		(AK_SPI0_BASE + 0x224)
#define SFC_INTERVAL		(AK_SPI0_BASE + 0x22c)

#define STATUS_TX_ROOM		BIT(2)
#define STATUS_RX_READY		BIT(3)
#define STATUS_DONE		BIT(4)

#define MODE_XIP_HOLD		BIT(0)
#define MODE_XIP_STOPPED	BIT(1)
#define MODE_XIP		BIT(2)
#define MODE_FIFO_RESET		BIT(4)
#define MODE_PARALLEL		BIT(6)

#define BAUD_DIV_MASK		0x3ff
#define BAUD_NOT_HYPER		BIT(30)
#define BAUD_CLK_MODE3		BIT(31)

#define XFER_LAST_BANK_MASK	0xf
#define XFER_DMA		BIT(30)
#define XFER_START		BIT(31)

/* Lanes (5:0, 0 = one), phases, sampling, encryption, chip select, polling */
#define IFACE_CLR		(GENMASK(16, 0) | GENMASK(21, 20) | GENMASK(28, 26))
#define IFACE_OPCODE		BIT(6)
#define IFACE_ADDR		BIT(7)
#define IFACE_WAIT		BIT(9)
#define IFACE_DATA		BIT(10)
#define IFACE_WRITE		BIT(14)
#define IFACE_DATA_REG		BIT(28)

#define LENGTH_ADDR(n)		(((n) - 1) << 2)
#define LENGTH_DATA(n)		(((n) - 1) << 6)

#define SFC_FIFO_WORDS		8
#define SFC_RX_WORDS		5
#define SFC_TX_WORDS		4
#define SFC_PHY_HZ		200000000
#define SFC_HZ			20000000
#define SFC_CHUNK		SZ_8K
#define SFC_SPINS		10000000

#define CMD_FAST_READ		0x0B

static int sfc_wait(ulong reg, u32 bit, bool set)
{
	unsigned int spins = SFC_SPINS;

	while (!(readl(reg) & bit) == set)
		if (!--spins)
			return -ETIMEDOUT;
	return 0;
}

static int sfc_tx(const u8 *buf, unsigned int len)
{
	while (len) {
		unsigned int i;

		if (sfc_wait(SFC_STATUS, STATUS_TX_ROOM, true))
			return -ETIMEDOUT;
		for (i = 0; i < SFC_FIFO_WORDS - SFC_TX_WORDS && len; i++) {
			unsigned int k = min(len, 4U);
			u32 w = 0;

			memcpy(&w, buf, k);
			writel(le32_to_cpu(w), SFC_FIFO);
			buf += k;
			len -= k;
		}
	}
	return sfc_wait(SFC_STATUS, STATUS_DONE, true);
}

static int sfc_rx(u8 *buf, unsigned int len)
{
	while (len) {
		unsigned int i;

		if (sfc_wait(SFC_STATUS, len >= 4 * SFC_RX_WORDS ?
			     STATUS_RX_READY : STATUS_DONE, true))
			return -ETIMEDOUT;
		for (i = 0; i < SFC_RX_WORDS && len; i++) {
			unsigned int k = min(len, 4U);
			u32 w = cpu_to_le32(readl(SFC_FIFO));

			memcpy(buf, &w, k);
			buf += k;
			len -= k;
		}
	}
	return sfc_wait(SFC_STATUS, STATUS_DONE, true);
}

static int sfc_xfer(u8 op, int addr, const u8 *out, u8 *in, unsigned int len)
{
	bool reg = len && len <= 4 && addr < 0;
	u32 iface = IFACE_OPCODE, length = 0, w = 0;
	int ret;

	setbits_le32(SFC_WORK_MODE, MODE_FIFO_RESET);
	if (sfc_wait(SFC_WORK_MODE, MODE_FIFO_RESET, false))
		return -ETIMEDOUT;

	if (addr >= 0) {
		iface |= IFACE_ADDR;
		length |= LENGTH_ADDR(3);
	}
	if (op == CMD_FAST_READ)
		iface |= IFACE_WAIT;
	if (len) {
		iface |= IFACE_DATA | (out ? IFACE_WRITE : 0) |
			 (reg ? IFACE_DATA_REG : 0);
		length |= LENGTH_DATA(len);
	}
	writel(op, SFC_OPCODE);
	writel(addr < 0 ? 0 : addr, SFC_ADDR);
	writel(0, SFC_MODE);
	writel(op == CMD_FAST_READ ? 8 - 1 : 0, SFC_WAIT);
	clrsetbits_le32(SFC_IFACE, IFACE_CLR, iface);
	writel(length, SFC_LENGTH);
	writel(0, SFC_INTERVAL);
	if (reg && out) {
		memcpy(&w, out, len);
		writel(le32_to_cpu(w), SFC_DATA);
	}

	writel(STATUS_DONE, SFC_STATUS);
	clrbits_le32(SFC_XFER, XFER_LAST_BANK_MASK | XFER_DMA);
	setbits_le32(SFC_XFER, XFER_START);

	if (!reg && out && len)
		ret = sfc_tx(out, len);
	else if (!reg && in && len)
		ret = sfc_rx(in, len);
	else
		ret = sfc_wait(SFC_STATUS, STATUS_DONE, true);
	if (!ret && reg && in) {
		w = cpu_to_le32(readl(SFC_DATA));
		memcpy(in, &w, len);
	}
	writel(STATUS_DONE, SFC_STATUS);
	return ret;
}

int ak_sfc_cmd(u8 op, int addr, const u8 *out, u8 *in, unsigned int len)
{
	int ret;

	while (in && addr >= 0 && len > SFC_CHUNK) {
		ret = sfc_xfer(op, addr, NULL, in, SFC_CHUNK);
		if (ret)
			return ret;
		addr += SFC_CHUNK;
		in += SFC_CHUNK;
		len -= SFC_CHUNK;
	}
	return sfc_xfer(op, addr, out, in, len);
}

/* The controller runs at PLL2 / 2, 200 MHz; BAUD divides that for the flash */
int ak_sfc_init(void)
{
	unsigned int div = DIV_ROUND_UP(ak_pll2_clk(), SFC_PHY_HZ) - 1;

	setbits_le32(AK_SYS_CLK_GATE, BIT(5));
	setbits_le32(AK_SYS_SOFT_RST, AK_RST_SPI_HSCLK | AK_RST_SPI0);
	ak_write_sync();
	clrbits_le32(AK_SYS_SPI_CLK, AK_SPI_CLK_EN);
	clrsetbits_le32(AK_SYS_SPI_CLK, AK_SPI_CLK_DIV_MASK,
			AK_SPI_CLK_DIV(min(div, 0xffU)));
	setbits_le32(AK_SYS_SPI_CLK, AK_SPI_CLK_APPLY);
	if (sfc_wait(AK_SYS_SPI_CLK, AK_SPI_CLK_APPLY, false)) {
		printf("SF: SPI0 clock divider not taken\n");
		return -ETIMEDOUT;
	}
	setbits_le32(AK_SYS_SPI_CLK, AK_SPI_CLK_EN);
	clrbits_le32(AK_SYS_CLK_GATE, BIT(5));
	clrbits_le32(AK_SYS_SOFT_RST, AK_RST_SPI_HSCLK | AK_RST_SPI0);
	ak_write_sync();
	clrsetbits_le32(AK_SYS_SHAREPIN_CFG(4), AK_AV130_SPI0_PINS_CLR,
			AK_AV130_SPI0_PINS);

	setbits_le32(SFC_WORK_MODE, MODE_XIP_HOLD);
	if (sfc_wait(SFC_WORK_MODE, MODE_XIP_STOPPED, true)) {
		printf("SF: SPI0 did not stop\n");
		return -ETIMEDOUT;
	}
	clrbits_le32(SFC_WORK_MODE, MODE_XIP | MODE_PARALLEL);
	/* Writes to BAUD are to be at least 1 us apart */
	clrsetbits_le32(SFC_BAUD, BAUD_DIV_MASK | BAUD_CLK_MODE3,
			(SFC_PHY_HZ / SFC_HZ - 1) | BAUD_NOT_HYPER);
	udelay(2);
	clrsetbits_le32(SFC_FIFO_THRES, 0xffff, SFC_RX_WORDS << 8 | SFC_TX_WORDS);
	clrsetbits_le32(SFC_CS_TIMING, 0xff, 0x99);
	clrsetbits_le32(SFC_RXDS2, 0xf << 28 | 0xff, 1 << 28);
	writel(0, SFC_INT_EN);
	return 0;
}

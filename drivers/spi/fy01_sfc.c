// SPDX-License-Identifier: GPL-2.0+
/*
 * Molchip FY01's flash controller: a DesignWare SSI with a command engine
 * in front of it. The engine takes an operation whole (opcode, up to five
 * bytes of address and dummies, up to 4 KiB of data in a buffer), which is
 * what spi-mem hands over.
 *
 * Written from the MC6630 SDK's U-Boot, drivers/spi/mc_spi.c.
 */

#include <common.h>
#include <dm.h>
#include <dm/device_compat.h>
#include <spi.h>
#include <spi-mem.h>
#include <time.h>
#include <asm/io.h>
#include <asm/arch/fy01.h>
#include <linux/delay.h>
#include <linux/iopoll.h>

#define SFC_CTRLR0		0x00
#define  SFC_CTRLR0_MODE3_8BIT	0xc7
#define SFC_SSIENR		0x08
#define SFC_SER			0x10
#define SFC_BAUDR		0x14
#define SFC_IMR			0x2c
#define SFC_ISR			0x30
#define  SFC_DONE		BIT(5)
#define SFC_ICR			0x48		/* reading it clears ISR */
#define SFC_RX_SAMPLE_DLY	0xf0
#define SFC_CCFGR		0xf4
#define SFC_TIMCR		0xfc
#define SFC_CMD_MODE		0x100
#define  SFC_MODE_WRITE		BIT(0)
#define  SFC_MODE_READ		BIT(1)
#define  SFC_MODE_DATA		(1 << 3)
#define  SFC_MODE_WIDTH(n)	((n) << 8)	/* data: 0 single, 1 dual */
#define SFC_START		0x104
#define SFC_CMD_SET0		0x108		/* 2:0 address, 27:16 data - 1 */
#define SFC_CMD_SET1		0x10c		/* opcode, address bytes 1 to 3 */
#define SFC_CMD_SET2		0x110		/* address bytes 4 and 5 */
#define SFC_BUF			0x1000
#define SFC_BUF_SIZE		0x1000
#define SFC_ADDR_MAX		5

/* CLK_SPIC_SEL 2 */
#define SFC_CLK			91400000

struct fy01_sfc_priv {
	void __iomem *regs;
	uint hz;
};

static void fy01_sfc_set_clk(struct fy01_sfc_priv *priv, uint hz)
{
	uint div = DIV_ROUND_UP(SFC_CLK, max(hz, 1U));

	/* The divider is even */
	div = min(ALIGN(div, 2), 0xfffeU);
	writel(0, priv->regs + SFC_SSIENR);
	writel(div, priv->regs + SFC_BAUDR);
	writel(1, priv->regs + SFC_SSIENR);
}

static int fy01_sfc_exec_op(struct spi_slave *slave,
			    const struct spi_mem_op *op)
{
	struct fy01_sfc_priv *priv = dev_get_priv(slave->dev->parent);
	void __iomem *buf = priv->regs + SFC_BUF;
	uint n = op->data.nbytes, naddr = op->addr.nbytes, i;
	u32 mode = SFC_MODE_WRITE, set0, v;
	u8 addr[SFC_ADDR_MAX + 3] = { 0 };
	int ret;

	for (i = 0; i < naddr; i++)
		addr[i] = op->addr.val >> (8 * (naddr - 1 - i));
	naddr += op->dummy.nbytes;

	set0 = naddr;
	if (n) {
		set0 |= (n - 1) << 16;
		mode = SFC_MODE_DATA |
		       SFC_MODE_WIDTH(op->data.buswidth == 2 ? 1 : 0);
		if (op->data.dir == SPI_MEM_DATA_IN)
			mode |= SFC_MODE_READ;
		else
			mode |= SFC_MODE_WRITE;
	}

	writel(mode, priv->regs + SFC_CMD_MODE);
	writel(set0, priv->regs + SFC_CMD_SET0);
	writel(op->cmd.opcode | addr[0] << 8 | addr[1] << 16 | addr[2] << 24,
	       priv->regs + SFC_CMD_SET1);
	writel(addr[3] | addr[4] << 8, priv->regs + SFC_CMD_SET2);

	/* The buffer takes and gives whole words */
	if (n && op->data.dir == SPI_MEM_DATA_OUT)
		for (i = 0; i < n; i += 4) {
			v = 0xffffffff;
			memcpy(&v, op->data.buf.out + i, min(n - i, 4U));
			writel(v, buf + i);
		}

	writel(1, priv->regs + SFC_START);
	ret = readl_poll_timeout(priv->regs + SFC_ISR, v, v & SFC_DONE,
				 1000000);
	readl(priv->regs + SFC_ICR);
	if (ret) {
		dev_err(slave->dev, "command %02x timed out\n", op->cmd.opcode);
		return ret;
	}

	if (n && op->data.dir == SPI_MEM_DATA_IN)
		for (i = 0; i < n; i += 4) {
			v = readl(buf + i);
			memcpy(op->data.buf.in + i, &v, min(n - i, 4U));
		}
	return 0;
}

static bool fy01_sfc_supports_op(struct spi_slave *slave,
				 const struct spi_mem_op *op)
{
	/* The opcode and the address go out on one line */
	return op->cmd.buswidth == 1 && op->cmd.nbytes == 1 &&
	       op->addr.buswidth <= 1 && op->dummy.buswidth <= 1 &&
	       op->data.buswidth <= 2 &&
	       op->addr.nbytes + op->dummy.nbytes <= SFC_ADDR_MAX;
}

static int fy01_sfc_adjust_op_size(struct spi_slave *slave,
				   struct spi_mem_op *op)
{
	op->data.nbytes = min_t(uint, op->data.nbytes, SFC_BUF_SIZE);
	return 0;
}

static int fy01_sfc_set_speed(struct udevice *bus, uint hz)
{
	struct fy01_sfc_priv *priv = dev_get_priv(bus);

	if (hz != priv->hz) {
		fy01_sfc_set_clk(priv, hz);
		priv->hz = hz;
	}
	return 0;
}

static int fy01_sfc_set_mode(struct udevice *bus, uint mode)
{
	return 0;
}

static int fy01_sfc_probe(struct udevice *bus)
{
	struct fy01_sfc_priv *priv = dev_get_priv(bus);

	priv->regs = dev_read_addr_ptr(bus);
	if (!priv->regs)
		return -EINVAL;

	writel(2, FY_CLK_SPIC_SEL);
	setbits_le32(FY_APB_BUS_CLK, FY_APB_BUS_SPIC);
	setbits_le32(FY_AHB_CLK, FY_AHB_CKG_SPIC | FY_AHB_CKG_SPIC_SSI);
	setbits_le32(FY_AHB_RST, FY_AHB_RST_SPIC);
	udelay(10);
	clrbits_le32(FY_AHB_RST, FY_AHB_RST_SPIC);

	writel(0, priv->regs + SFC_SSIENR);
	writel(SFC_CTRLR0_MODE3_8BIT, priv->regs + SFC_CTRLR0);
	writel(SFC_DONE, priv->regs + SFC_IMR);
	writel(0, priv->regs + SFC_RX_SAMPLE_DLY);
	writel(0, priv->regs + SFC_TIMCR);
	writel(0, priv->regs + SFC_CCFGR);
	writel(1, priv->regs + SFC_SER);
	fy01_sfc_set_clk(priv, 25000000);
	return 0;
}

static const struct spi_controller_mem_ops fy01_sfc_mem_ops = {
	.adjust_op_size = fy01_sfc_adjust_op_size,
	.supports_op = fy01_sfc_supports_op,
	.exec_op = fy01_sfc_exec_op,
};

static const struct dm_spi_ops fy01_sfc_ops = {
	.mem_ops = &fy01_sfc_mem_ops,
	.set_speed = fy01_sfc_set_speed,
	.set_mode = fy01_sfc_set_mode,
};

static const struct udevice_id fy01_sfc_ids[] = {
	{ .compatible = "molchip,fy01-sfc" },
	{ }
};

U_BOOT_DRIVER(fy01_sfc) = {
	.name = "fy01_sfc",
	.id = UCLASS_SPI,
	.of_match = fy01_sfc_ids,
	.ops = &fy01_sfc_ops,
	.priv_auto = sizeof(struct fy01_sfc_priv),
	.probe = fy01_sfc_probe,
};

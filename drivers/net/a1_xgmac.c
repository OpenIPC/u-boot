// SPDX-License-Identifier: GPL-2.0+
/* Ingenic A1 GMAC0 (Synopsys DWC XGMAC), set up as the A1 SDK 1.7.0 does */

#include <common.h>
#include <malloc.h>
#include <memalign.h>
#include <miiphy.h>
#include <net.h>
#include <netdev.h>
#include <asm/addrspace.h>
#include <asm/gpio.h>
#include <asm/io.h>
#include <asm/arch/clk.h>
#include <asm/arch/cpm.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/iopoll.h>
#include <linux/mii.h>
#include <mach/ingenic.h>
#include <asm/jz_cache.h>

#define A1_GMAC0_BASE		0x130b0000
#define A1_GMAC0_PINS		0x7fff			/* PA00-PA14 */
#define A1_GMAC0_PHY_RESET	GPIO_PC(18)		/* active low */
#define A1_GMAC0_PHY_ADDR	0

#define MAC_TX_CONFIG		0x0000
#define  TX_CONFIG_SS		GENMASK(31, 29)
#define  TX_CONFIG_SS_100	(4u << 29)
#define  TX_CONFIG_SS_10	(7u << 29)
#define  TX_CONFIG_JD		BIT(16)
#define  TX_CONFIG_TC		BIT(12)
#define  TX_CONFIG_TE		BIT(0)
#define MAC_RX_CONFIG		0x0004
#define  RX_CONFIG_GPSLCE	BIT(6)
#define  RX_CONFIG_WD		BIT(7)
#define  RX_CONFIG_GPSL_1536	(1536 << 16)
#define  RX_CONFIG_CST		BIT(2)
#define  RX_CONFIG_ACS		BIT(1)
#define  RX_CONFIG_RE		BIT(0)
#define MAC_PACKET_FILTER	0x0008
#define  FILTER_RA		BIT(31)
#define MAC_RXQ_CTRL0		0x00a0
#define  RXQ0EN			GENMASK(1, 0)
#define  RXQ0EN_DCB		2
#define MAC_MDIO_ADDR		0x0200
#define MAC_MDIO_DATA		0x0204
#define  MDIO_BUSY		BIT(22)
#define  MDIO_SADDR		BIT(18)
#define  MDIO_READ		(3 << 16)
#define  MDIO_WRITE		(1 << 16)
#define MAC_MDIO_C22P		0x0220
#define MAC_ADDR0_HIGH		0x0300
#define MAC_ADDR0_LOW		0x0304
#define MTL_RXQ_DMA_MAP0	0x1030
#define DMA_MODE		0x3000
#define  DMA_MODE_SWR		BIT(0)
#define DMA_SYSBUS_MODE		0x3004
#define  SYSBUS_WR_OSR_LMT	GENMASK(29, 24)
#define  SYSBUS_RD_OSR_LMT	GENMASK(21, 16)
#define  SYSBUS_BLEN		GENMASK(7, 1)
#define  SYSBUS_BLEN32		BIT(4)
#define  SYSBUS_UNDEF		BIT(0)
#define DMA_RX_EDMA_CTRL	0x3044
#define DMA_CH_CONTROL		0x3100
#define  CH_PBLx8		BIT(16)
#define DMA_CH_TX_CONTROL	0x3104
#define  CH_PBL			GENMASK(21, 16)
#define  CH_PBL_8		(8 << 16)
#define  CH_TX_OSP		BIT(4)
#define  CH_START		BIT(0)
#define DMA_CH_RX_CONTROL	0x3108
#define  CH_RBSZ		GENMASK(14, 1)
#define  CH_RBSZ_SHIFT		1
#define DMA_CH_TXDESC_HI	0x3110
#define DMA_CH_TXDESC_LO	0x3114
#define DMA_CH_RXDESC_HI	0x3118
#define DMA_CH_RXDESC_LO	0x311c
#define DMA_CH_TX_TAIL		0x3124
#define DMA_CH_RX_TAIL		0x312c
#define DMA_CH_TX_RING_LEN	0x3130
#define DMA_CH_RX_RING_LEN	0x3134

#define TDES2_B1L		GENMASK(13, 0)
#define DES3_OWN		BIT(31)
#define TDES3_FD		BIT(29)
#define TDES3_LD		BIT(28)
#define TDES3_FL		GENMASK(14, 0)
#define RDES3_ES		BIT(15)
#define RDES3_PL		GENMASK(13, 0)

#define CPM_MAC0PHYC_MODE	GENMASK(1, 0)
#define CPM_MAC0PHYC_RMII	2

#define RING			16
#define BUF_SIZE		2048

struct xgmac_desc {
	u32 des[4];
};

struct a1_xgmac {
	/* rings and buffers, all touched through KSEG1 but what TX sends */
	struct xgmac_desc *tx, *rx;
	u8 *rxbuf;
	u32 tx_cur, rx_cur;
};

static void __iomem *const xgmac = (void __iomem *)CKSEG1ADDR(A1_GMAC0_BASE);

static void xgmac_clrset(u32 off, u32 clr, u32 set)
{
	clrsetbits_le32(xgmac + off, clr, set);
}

static int xgmac_mdio(int addr, int reg, u32 cmd)
{
	u32 v;

	setbits_le32(xgmac + MAC_MDIO_C22P, BIT(addr));
	writel(addr << 16 | (reg & 0x1f), xgmac + MAC_MDIO_ADDR);
	writel(MDIO_BUSY | MDIO_SADDR | cmd, xgmac + MAC_MDIO_DATA);
	if (readl_poll_timeout(xgmac + MAC_MDIO_DATA, v, !(v & MDIO_BUSY),
			       100000))
		return -ETIMEDOUT;
	return v & 0xffff;
}

static int xgmac_mdio_read(struct mii_dev *bus, int addr, int devad, int reg)
{
	return xgmac_mdio(addr, reg, MDIO_READ);
}

static int xgmac_mdio_write(struct mii_dev *bus, int addr, int devad, int reg,
			    u16 val)
{
	int ret = xgmac_mdio(addr, reg, MDIO_WRITE | val);

	return ret < 0 ? ret : 0;
}

/* A PHY that is not there reads as all ones, or as all zeros */
static bool xgmac_phy_present(u32 *id)
{
	int hi = xgmac_mdio(A1_GMAC0_PHY_ADDR, MII_PHYSID1, MDIO_READ);
	int lo = xgmac_mdio(A1_GMAC0_PHY_ADDR, MII_PHYSID2, MDIO_READ);

	if (hi < 0 || lo < 0)
		return false;
	*id = hi << 16 | lo;
	return *id && *id != 0xffffffff;
}

static int xgmac_write_hwaddr(struct eth_device *dev)
{
	const u8 *m = dev->enetaddr;

	writel(m[4] | m[5] << 8, xgmac + MAC_ADDR0_HIGH);
	writel(m[0] | m[1] << 8 | m[2] << 16 | m[3] << 24,
	       xgmac + MAC_ADDR0_LOW);
	return 0;
}

static int xgmac_link(struct eth_device *dev)
{
	ulong start = get_timer(0);
	int bmsr;

	/* BMSR latches a link loss: the first read may be stale */
	xgmac_mdio(A1_GMAC0_PHY_ADDR, MII_BMSR, MDIO_READ);
	do {
		bmsr = xgmac_mdio(A1_GMAC0_PHY_ADDR, MII_BMSR, MDIO_READ);
		if (bmsr >= 0 && (bmsr & BMSR_LSTATUS) &&
		    (bmsr & BMSR_ANEGCOMPLETE))
			return 0;
		mdelay(1);
	} while (get_timer(start) < 5000);
	printf("%s: no link\n", dev->name);
	return -ENETDOWN;
}

static int xgmac_init(struct eth_device *dev, struct bd_info *bis)
{
	struct a1_xgmac *p = dev->priv;
	int speed, i;
	u32 v;

	clrsetbits_le32((void __iomem *)CKSEG1ADDR(CPM_BASE + CPM_MAC0PHYC),
			CPM_MAC0PHYC_MODE, CPM_MAC0PHYC_RMII);
	if (xgmac_link(dev))
		return -1;
	speed = miiphy_speed(dev->name, A1_GMAC0_PHY_ADDR);

	setbits_le32(xgmac + DMA_MODE, DMA_MODE_SWR);
	if (readl_poll_timeout(xgmac + DMA_MODE, v, !(v & DMA_MODE_SWR),
			       100000)) {
		printf("%s: DMA reset timeout\n", dev->name);
		return -1;
	}

	memset(p->tx, 0, RING * sizeof(*p->tx));
	for (i = 0; i < RING; i++) {
		p->rx[i].des[0] = CPHYSADDR(p->rxbuf + i * BUF_SIZE);
		p->rx[i].des[1] = 0;
		p->rx[i].des[2] = 0;
		p->rx[i].des[3] = DES3_OWN;
	}
	p->tx_cur = 0;
	p->rx_cur = 0;

	xgmac_clrset(DMA_SYSBUS_MODE,
		     SYSBUS_WR_OSR_LMT | SYSBUS_RD_OSR_LMT | SYSBUS_BLEN,
		     1 << 24 | 1 << 16 | SYSBUS_BLEN32 | SYSBUS_UNDEF);
	writel(0xc0000000, xgmac + DMA_RX_EDMA_CTRL);
	xgmac_clrset(DMA_CH_CONTROL, 0, CH_PBLx8);

	xgmac_clrset(DMA_CH_RX_CONTROL, CH_PBL | CH_RBSZ,
		     CH_PBL_8 | BUF_SIZE << CH_RBSZ_SHIFT);
	writel(0, xgmac + DMA_CH_RXDESC_HI);
	writel(CPHYSADDR(p->rx), xgmac + DMA_CH_RXDESC_LO);
	writel(CPHYSADDR(&p->rx[RING - 1]), xgmac + DMA_CH_RX_TAIL);

	xgmac_clrset(DMA_CH_TX_CONTROL, CH_PBL, CH_PBL_8 | CH_TX_OSP);
	writel(0, xgmac + DMA_CH_TXDESC_HI);
	writel(CPHYSADDR(p->tx), xgmac + DMA_CH_TXDESC_LO);
	writel(CPHYSADDR(p->tx), xgmac + DMA_CH_TX_TAIL);

	xgmac_write_hwaddr(dev);

	clk_set_rate(MAC0PHY, speed == 100 ? 25000000 : 50000000);
	xgmac_clrset(MAC_TX_CONFIG, TX_CONFIG_SS, TX_CONFIG_JD |
		     (speed == 100 ? TX_CONFIG_SS_100 : TX_CONFIG_SS_10));
	xgmac_clrset(MAC_RX_CONFIG, 0, RX_CONFIG_GPSLCE | RX_CONFIG_WD |
		     RX_CONFIG_GPSL_1536 | RX_CONFIG_CST | RX_CONFIG_ACS);

	xgmac_clrset(MTL_RXQ_DMA_MAP0, 0xff, 0);
	xgmac_clrset(MAC_RXQ_CTRL0, RXQ0EN, RXQ0EN_DCB);
	xgmac_clrset(MAC_PACKET_FILTER, 0, FILTER_RA);
	writel(RING - 1, xgmac + DMA_CH_TX_RING_LEN);
	writel(RING - 1, xgmac + DMA_CH_RX_RING_LEN);

	xgmac_clrset(MAC_TX_CONFIG, 0, TX_CONFIG_TE | TX_CONFIG_TC);
	xgmac_clrset(DMA_CH_RX_CONTROL, 0, CH_START);
	xgmac_clrset(MAC_RX_CONFIG, 0, RX_CONFIG_RE);
	xgmac_clrset(DMA_CH_TX_CONTROL, 0, CH_START);
	return 0;
}

static int xgmac_send(struct eth_device *dev, void *packet, int length)
{
	struct a1_xgmac *p = dev->priv;
	struct xgmac_desc *d = &p->tx[p->tx_cur];
	ulong start;

	flush_dcache_all();
	flush_l2cache_all();
	d->des[0] = CPHYSADDR(packet);
	d->des[1] = 0;
	d->des[2] = length & TDES2_B1L;
	__sync();
	d->des[3] = DES3_OWN | TDES3_FD | TDES3_LD | (length & TDES3_FL);
	__sync();

	p->tx_cur = (p->tx_cur + 1) % RING;
	writel(CPHYSADDR(&p->tx[p->tx_cur]), xgmac + DMA_CH_TX_TAIL);

	start = get_timer(0);
	while (readl(&d->des[3]) & DES3_OWN) {
		if (get_timer(start) > 1000) {
			printf("%s: TX timeout\n", dev->name);
			return -1;
		}
	}
	return 0;
}

static int xgmac_recv(struct eth_device *dev)
{
	struct a1_xgmac *p = dev->priv;
	struct xgmac_desc *d = &p->rx[p->rx_cur];
	u8 *buf = p->rxbuf + p->rx_cur * BUF_SIZE;
	u32 des3 = readl(&d->des[3]);
	int length;

	if (des3 & DES3_OWN)
		return -1;
	length = des3 & RDES3_PL;
	if (!(des3 & RDES3_ES) && length <= PKTSIZE_ALIGN) {
		memcpy(net_rx_packets[0], buf, length);
		net_process_received_packet(net_rx_packets[0], length);
	}

	d->des[0] = CPHYSADDR(buf);
	d->des[1] = 0;
	d->des[2] = 0;
	__sync();
	d->des[3] = DES3_OWN;
	__sync();
	writel(CPHYSADDR(d), xgmac + DMA_CH_RX_TAIL);
	p->rx_cur = (p->rx_cur + 1) % RING;
	return length;
}

static void xgmac_halt(struct eth_device *dev)
{
	xgmac_clrset(DMA_CH_TX_CONTROL, CH_START, 0);
	xgmac_clrset(MAC_RX_CONFIG, RX_CONFIG_RE, 0);
	xgmac_clrset(MAC_TX_CONFIG, TX_CONFIG_TE, 0);
	xgmac_clrset(DMA_CH_RX_CONTROL, CH_START, 0);
}

static void *xgmac_alloc(size_t size)
{
	void *p = memalign(ARCH_DMA_MINALIGN, size);

	if (!p)
		return NULL;
	memset(p, 0, size);
	/* only the uncached alias is used from here on */
	flush_dcache_all();
	flush_l2cache_all();
	return (void *)CKSEG1ADDR(p);
}

int a1_xgmac_initialize(struct bd_info *bis)
{
	struct eth_device *dev;
	struct a1_xgmac *p;
	struct mii_dev *bus;
	u32 id;

	gpio_set_func(GPIO_PORT_A, GPIO_FUNC_0, A1_GMAC0_PINS);
	/* not used, but the SDK sets it */
	clk_set_rate(MAC0PTPCDR, 50000000);
	clk_set_rate(MAC0PHY, 25000000);

	/* The SDK: do not change this reset sequence */
	mdelay(5);
	gpio_direction_output(A1_GMAC0_PHY_RESET, 0);
	mdelay(12);
	gpio_direction_output(A1_GMAC0_PHY_RESET, 1);
	mdelay(80);

	bus = mdio_alloc();
	if (!bus)
		return -ENOMEM;
	strcpy(bus->name, "eth0");
	bus->read = xgmac_mdio_read;
	bus->write = xgmac_mdio_write;
	mdio_register(bus);

	if (!xgmac_phy_present(&id)) {
		printf("eth0: no PHY\n");
		return -ENODEV;
	}
	printf("eth0: PHY %08x\n", id);
	if (id == 0x00000128) {
		/* SZ18201: sleep mode off, its clock does not come back */
		xgmac_mdio_write(bus, A1_GMAC0_PHY_ADDR, 0, 0x1e, 0x2027);
		xgmac_mdio_write(bus, A1_GMAC0_PHY_ADDR, 0, 0x1f, 0x2026);
	}

	dev = calloc(1, sizeof(*dev));
	p = calloc(1, sizeof(*p));
	if (!dev || !p)
		return -ENOMEM;
	p->tx = xgmac_alloc(RING * sizeof(*p->tx));
	p->rx = xgmac_alloc(RING * sizeof(*p->rx));
	p->rxbuf = xgmac_alloc(RING * BUF_SIZE);
	if (!p->tx || !p->rx || !p->rxbuf)
		return -ENOMEM;

	strcpy(dev->name, "eth0");
	dev->iobase = A1_GMAC0_BASE;
	dev->priv = p;
	dev->init = xgmac_init;
	dev->halt = xgmac_halt;
	dev->send = xgmac_send;
	dev->recv = xgmac_recv;
	dev->write_hwaddr = xgmac_write_hwaddr;
	return eth_register(dev);
}

// SPDX-License-Identifier: GPL-2.0+
/*
 * HiSilicon's STMMAC (a Synopsys GMAC behind the TNK TOE wrapper, two MACs
 * on one MDIO bus), from the Hi3536 SDK V2.0.2.0 U-Boot 2010.06
 * drivers/net/stmmac/stmmac.c, as a legacy eth_device.
 *
 * As the vendor's: one TX descriptor and a ring of two RX descriptors, the
 * MAC whose PHY reports a link first is the one used. Unlike it the data
 * cache is on here, so descriptors and buffers are flushed to the DMA and
 * invalidated back from it, and an RX buffer is net_rx_packets[0]'s size.
 */
#include "stmmac.h"
#include "ctrl.h"
#include "mdio.h"
#if defined(CONFIG_TARGET_HI3535)
#include "sys_hi3535.h"
#elif defined(CONFIG_TARGET_HI3521V100_FAMILY)
#include "sys_godarm.h"
#else
#include "sys_hi3536.h"
#endif
#include <cpu_func.h>
#include <env.h>
#include <netdev.h>

#define DMA_CONTROL_TNK		0x3200000

#define INTERFACE_MODE_RGMII	0x20
#define INTERFACE_MODE_MII	0x0
#define INTERFACE_MODE_RMII	0x80

#ifndef STMMAC_SINGLE_MAC
static struct stmmac_netdev_local g_stmmac_ld[2];
#else
static struct stmmac_netdev_local g_stmmac_ld[1];
#endif
static struct stmmac_netdev_local *stmmac_curr;

char GMAC0_PHY_NAME[MAX_PHY_NAME_LEN];
#ifndef STMMAC_SINGLE_MAC
char GMAC1_PHY_NAME[MAX_PHY_NAME_LEN];
#endif
unsigned char GMAC0_PHY_ADDR = STMMAC_PHYADDR0;
#ifndef STMMAC_SINGLE_MAC
unsigned char GMAC1_PHY_ADDR = STMMAC_PHYADDR1;
#endif

static unsigned int rx_flag;
/* the descriptor rx_flag names is the DMA's, waiting for a frame */
static int rx_armed;
static unsigned int g_interface_mode = INTERFACE_MODE_RGMII;

/* Each descriptor alone in its cache lines */
static union {
	struct dma_desc_rx d;
	u8 pad[ALIGN(sizeof(struct dma_desc_rx), ARCH_DMA_MINALIGN)];
} rd_buf __aligned(ARCH_DMA_MINALIGN);
static union {
	struct dma_desc_tx d;
	u8 pad[ALIGN(sizeof(struct dma_desc_tx), ARCH_DMA_MINALIGN)];
} td_buf __aligned(ARCH_DMA_MINALIGN);
#define rd (rd_buf.d)
#define td (td_buf.d)

static void desc_flush(void *d)
{
	flush_dcache_range((unsigned long)d,
			   (unsigned long)d + ARCH_DMA_MINALIGN);
}

static void desc_inval(void *d)
{
	invalidate_dcache_range((unsigned long)d,
				(unsigned long)d + ARCH_DMA_MINALIGN);
}

static void stmmac_init_hw_desc_queue(struct stmmac_netdev_local *ld)
{
	memset(&td, 0, sizeof(td));
	td.status = TXDESCENDOFRING;
	desc_flush(&td);
	writel((unsigned long)&td, ld->iobase_dma + DMA_TX_BASE_ADDR);

	memset(&rd, 0, sizeof(rd));
	rd.length_1 = RXDESCENDOFRING;
	desc_flush(&rd);
	writel((unsigned long)&rd, ld->iobase_dma + DMA_RCV_BASE_ADDR);
}

static void stmmac_net_adjust_link(struct stmmac_netdev_local *ld)
{
	unsigned char phyaddr;
	char *phy_name = GMAC0_PHY_NAME;
	int newval = 0;
	int speed;

#ifndef STMMAC_SINGLE_MAC
	phyaddr = (ld->port == GMAC0_PORT) ? GMAC0_PHY_ADDR : GMAC1_PHY_ADDR;
#else
	phyaddr = GMAC0_PHY_ADDR;
#endif

	if (miiphy_link(phy_name, phyaddr) <= 0)
		return;

	speed = miiphy_speed(phy_name, phyaddr);
	if (miiphy_duplex(phy_name, phyaddr) == FULL) {
#ifdef CONFIG_TNK
		newval |= 0x10;
#endif
		if (speed == _1000BASET) {
			writel(0x280c, ld->iobase_gmac + MAC_CTRL_REG);
		} else if (speed == _100BASET) {
#ifdef CONFIG_TNK
			newval |= 0x3;
#endif
			writel(0xe80c, ld->iobase_gmac + MAC_CTRL_REG);
		} else if (speed == _10BASET) {
#ifdef CONFIG_TNK
			newval |= 0x1;
#endif
			writel(0xa80c, ld->iobase_gmac + MAC_CTRL_REG);
		}
	} else {
		if (speed == _100BASET) {
#ifdef CONFIG_TNK
			newval |= 0x3;
#endif
			writel(0xe00c, ld->iobase_gmac + MAC_CTRL_REG);
		} else if (speed == _10BASET) {
#ifdef CONFIG_TNK
			newval |= 0x1;
#endif
			writel(0xa00c, ld->iobase_gmac + MAC_CTRL_REG);
		}
	}

#ifdef CONFIG_TNK
	newval |= 0xc;
	/* MAC interface mode: mii, rmii, rgmii */
	newval |= g_interface_mode;
	if (ld->port)
		newval |= newval << 16;
#ifdef STMMAC_SINGLE_MAC
	reset_mac_interface_single(newval);
#else
	reset_mac_interface_dual(newval);
#endif
#endif

	ld->link_stat = STMMAC_LINKED;
}

static int stmmac_recv(struct eth_device *dev)
{
	struct stmmac_netdev_local *ld = stmmac_curr;
	int timeout_us = 100000;
	u32 status;
	int len;

	if (!ld)
		return -1;

	/*
	 * Arm the descriptor once; one that timed out stays the DMA's, so a
	 * frame landing after the timeout is found by the next call, and the
	 * DMA and rx_flag stay on the same descriptor.
	 */
	if (!rx_armed) {
		invalidate_dcache_range((unsigned long)net_rx_packets[0],
					(unsigned long)net_rx_packets[0] +
					PKTSIZE_ALIGN);
		if (rx_flag == 0) {
			rd.length_0 |= PKTSIZE_ALIGN;
			rd.buffer1_0 = (unsigned long)net_rx_packets[0];
			rd.status_0 = DESCOWNBYDMA;
		} else {
			rd.length_1 |= PKTSIZE_ALIGN;
			rd.buffer1_1 = (unsigned long)net_rx_packets[0];
			rd.status_1 = DESCOWNBYDMA;
		}
		desc_flush(&rd);
		rx_armed = 1;
	}

#ifdef CONFIG_TNK
	writel(DMA_CONTROL_SR | DMA_CONTROL_TNK, ld->iobase_dma + DMA_CONTROL);
#else
	writel(DMA_CONTROL_SR, ld->iobase_dma + DMA_CONTROL);
#endif

	do {
		/* receive poll demand */
		writel(0x1, ld->iobase_dma + DMA_RCV_POLL_DEMAND);
		desc_inval(&rd);
		status = rx_flag ? rd.status_1 : rd.status_0;
	} while (--timeout_us && (status & DESCOWNBYDMA));

	/* nothing yet: the descriptor stays armed for the next call */
	if (!timeout_us)
		return 0;
	rx_armed = 0;

	len = ((status & DESCRXLENTHMASK) >> DESCRXLENTHSHIFT) - 4;
	invalidate_dcache_range((unsigned long)net_rx_packets[0],
				(unsigned long)net_rx_packets[0] +
				PKTSIZE_ALIGN);
	if (len > 0 && len <= PKTSIZE_ALIGN)
		net_process_received_packet(net_rx_packets[0], len);

	if (rx_flag == 0) {
		memset(&rd, 0, 16);
		rx_flag = 1;
	} else {
		memset((u8 *)&rd + 16, 0, 16);
		rd.length_1 = RXDESCENDOFRING;
		rx_flag = 0;
	}
	desc_flush(&rd);

	return 0;
}

static int stmmac_send(struct eth_device *dev, void *packet, int length)
{
	struct stmmac_netdev_local *ld = stmmac_curr;
	int timeout_us = 100000;

	if (!ld)
		return -1;

	flush_dcache_range((unsigned long)packet & ~(ARCH_DMA_MINALIGN - 1),
			   ALIGN((unsigned long)packet + length,
				 ARCH_DMA_MINALIGN));

	td.length = (length << DESCTXSIZESHIFT) & DESCTXSIZEMASK;
	td.status |= DESCTXFIRST | DESCTXLAST;
	td.status |= DESCOWNBYDMA;
	td.buffer1 = (unsigned long)packet;
	desc_flush(&td);

#ifdef CONFIG_TNK
	writel(DMA_CONTROL_ST | DMA_CONTROL_TNK, ld->iobase_dma + DMA_CONTROL);
#else
	writel(DMA_CONTROL_ST, ld->iobase_dma + DMA_CONTROL);
	writel(1, ld->iobase_dma + DMA_XMT_POLL_DEMAND);
#endif

	do {
		desc_inval(&td);
	} while (--timeout_us && (td.status & DESCOWNBYDMA));

	/* the DMA still owns it: stop TX before the descriptor is reused */
	if (!timeout_us)
		writel(readl(ld->iobase_dma + DMA_CONTROL) & ~DMA_CONTROL_ST,
		       ld->iobase_dma + DMA_CONTROL);

	memset(&td, 0, sizeof(td));
	td.status = TXDESCENDOFRING;
	desc_flush(&td);

	return timeout_us ? 0 : -1;
}

static void stmmac_dev_probe_init(int port)
{
	struct stmmac_netdev_local *ld = &g_stmmac_ld[port];

	ld->port = port;
	ld->iobase_gmac = STMMAC_IOBASE + ld->port * 0x4000;
	ld->iobase_dma = STMMAC_IOBASE_DMA + ld->port * 0x100;
#ifndef STMMAC_SINGLE_MAC
	ld->phy_name = (port == GMAC0_PORT) ? GMAC0_PHY_NAME : GMAC1_PHY_NAME;
#else
	ld->phy_name = GMAC0_PHY_NAME;
#endif

	stmmac_sys_init(ld);
	stmmac_init_hw_desc_queue(ld);
	rx_flag = 0;
	rx_armed = 0;
}

static int stmmac_env_phyaddr(const char *name, unsigned char *addr)
{
	const char *s = env_get(name);
	unsigned long tmp;

	if (!s)
		return 0;
	tmp = simple_strtoul(s, NULL, 10);
	if (tmp == 0)
		printf("Detected env '%s' set to 0, is it right?\n", name);
	else if (tmp >= 0xff) {
		printf("Detected env '%s' greater than 0xff\n", name);
		return -1;
	}
	*addr = (unsigned char)tmp;
	return 0;
}

static int stmmac_hw_init(void)
{
	const char *mdio_intf;

	/* mdio_intf=mii|rmii|rgmii picks the MAC interface, rgmii default */
	mdio_intf = env_get("mdio_intf");
	if (mdio_intf) {
		if (!strncmp(mdio_intf, "mii", 3))
			g_interface_mode = INTERFACE_MODE_MII;
		else if (!strncmp(mdio_intf, "rgmii", 5))
			g_interface_mode = INTERFACE_MODE_RGMII;
		else if (!strncmp(mdio_intf, "rmii", 4))
			g_interface_mode = INTERFACE_MODE_RMII;
		else
			printf("Invalid mdio_intf (mii, rgmii or rmii), using rgmii\n");
	}

	if (stmmac_env_phyaddr("phyaddr0", &GMAC0_PHY_ADDR))
		return -1;
#ifndef STMMAC_SINGLE_MAC
	if (stmmac_env_phyaddr("phyaddr1", &GMAC1_PHY_ADDR))
		return -1;
#endif

	memset(g_stmmac_ld, 0, sizeof(g_stmmac_ld));

	if (stmmac_mdiobus_driver_init()) {
		printf("Init mdio bus fail!\n");
		return -1;
	}

	if (!get_phy_device(GMAC0_PHY_NAME, GMAC0_PHY_ADDR))
		stmmac_dev_probe_init(GMAC0_PORT);
#ifndef STMMAC_SINGLE_MAC
	if (!get_phy_device(GMAC1_PHY_NAME, GMAC1_PHY_ADDR))
		stmmac_dev_probe_init(GMAC1_PORT);
#endif

	return 0;
}

static void stmmac_exit(int port)
{
	struct stmmac_netdev_local *ld = &g_stmmac_ld[port];
	u32 data;

	data = readl(ld->iobase_dma + DMA_CONTROL);
	data &= ~(DMA_CONTROL_ST | DMA_CONTROL_SR);
	writel(data, ld->iobase_dma + DMA_CONTROL);

	data = readl(ld->iobase_gmac + MAC_CTRL_REG);
	data &= ~MAC_ENABLE_TX;
	writel(data, ld->iobase_gmac + MAC_CTRL_REG);
	data &= ~MAC_RNABLE_RX;
	writel(data, ld->iobase_gmac + MAC_CTRL_REG);
}

static void stmmac_halt(struct eth_device *dev)
{
	if (g_stmmac_ld[GMAC0_PORT].iobase_gmac)
		stmmac_exit(GMAC0_PORT);
#ifndef STMMAC_SINGLE_MAC
	if (g_stmmac_ld[GMAC1_PORT].iobase_gmac)
		stmmac_exit(GMAC1_PORT);
#endif
}

static int stmmac_try_port(int port, unsigned char addr)
{
	if (get_phy_device(GMAC0_PHY_NAME, addr) ||
	    !g_stmmac_ld[port].iobase_gmac)
		return 0;
	g_stmmac_ld[port].link_stat = 0;
	stmmac_net_adjust_link(&g_stmmac_ld[port]);
	if (g_stmmac_ld[port].link_stat & STMMAC_LINKED) {
		stmmac_curr = &g_stmmac_ld[port];
		return 1;
	}
	return 0;
}

static int stmmac_init(struct eth_device *dev, struct bd_info *bd)
{
	static int phy_reset_done;
	int count = DEFAULT_PHY_LINK_TIMES;
	const char *timeout;
	u32 data;

	timeout = env_get("phy_link_time");
	if (timeout)
		count = simple_strtoul(timeout, NULL, 10);

	/* the PHYs are reset once, at the first use */
	if (!phy_reset_done) {
		phy_reset_done = 1;
		stmmac_external_phy_reset(GMAC0_PORT);
#ifndef STMMAC_SINGLE_MAC
		stmmac_external_phy_reset(GMAC1_PORT);
#endif
	}

	if (stmmac_hw_init()) {
		printf("gmac: init fail!\n");
		return -1;
	}

	stmmac_curr = NULL;
	while (count--) {
		if (stmmac_try_port(GMAC0_PORT, GMAC0_PHY_ADDR))
			break;
#ifndef STMMAC_SINGLE_MAC
		if (stmmac_try_port(GMAC1_PORT, GMAC1_PHY_ADDR))
			break;
#endif
	}
	if (!stmmac_curr) {
		printf("PHY not link!\n");
		stmmac_halt(dev);
		return -1;
	}

	stmmac_hw_set_macaddress(stmmac_curr, (char *)dev->enetaddr);

	writel(MMC_COUNTER_ENA, stmmac_curr->iobase_gmac + MMC_CTRL);
	writel(0x60f, stmmac_curr->iobase_gmac + GMAC_INT_MASK);
	writel(0xffffffff, stmmac_curr->iobase_gmac + MMC_INTR_MASK_RX);
	writel(0xffffffff, stmmac_curr->iobase_gmac + MMC_INTR_MASK_TX);
	writel(0xffffffff, stmmac_curr->iobase_dma + MMC_IPC_INTR_MASK_RX);
	writel(0x00000000, stmmac_curr->iobase_dma + DMA_INTR_ENA);
	writel(0x1ffff, stmmac_curr->iobase_dma + DMA_STATUS);

	data = readl(stmmac_curr->iobase_dma + DMA_CONTROL);
	data |= DMA_CONTROL_ST | DMA_CONTROL_SR;
	writel(data, stmmac_curr->iobase_dma + DMA_CONTROL);

	return 0;
}

static int stmmac_write_hwaddr(struct eth_device *dev)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(g_stmmac_ld); i++)
		if (g_stmmac_ld[i].iobase_gmac)
			stmmac_hw_set_macaddress(&g_stmmac_ld[i],
						 (char *)dev->enetaddr);
	return 0;
}

int stmmac_initialize(struct bd_info *bis)
{
	struct eth_device *dev;

	snprintf(GMAC0_PHY_NAME, sizeof(GMAC0_PHY_NAME), "mdio0");
#ifndef STMMAC_SINGLE_MAC
	snprintf(GMAC1_PHY_NAME, sizeof(GMAC1_PHY_NAME), "mdio0");
#endif

	dev = calloc(1, sizeof(*dev));
	if (!dev)
		return -ENOMEM;

	dev->iobase = STMMAC_GMACADDR;
	dev->init = stmmac_init;
	dev->halt = stmmac_halt;
	dev->send = stmmac_send;
	dev->recv = stmmac_recv;
	dev->write_hwaddr = stmmac_write_hwaddr;
	snprintf(dev->name, sizeof(dev->name), "stmmac");

	eth_register(dev);

	/* the MDIO bus now, so `mii` works before the first transfer */
	return stmmac_mdiobus_driver_init();
}

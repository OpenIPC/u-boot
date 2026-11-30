// SPDX-License-Identifier: GPL-2.0+
/*
 * MDIO of HiSilicon's STMMAC, from the Hi3536 SDK V2.0.2.0 U-Boot 2010.06
 * drivers/net/stmmac/mdio.c, on the U-Boot mii_dev bus.
 */
#include "mdio.h"
#include "ctrl.h"
#include "stmmac.h"
#if defined(CONFIG_TARGET_HI3535)
#include "sys_hi3535.h"
#elif defined(CONFIG_TARGET_HI3521V100_FAMILY)
#include "sys_godarm.h"
#else
#include "sys_hi3536.h"
#endif

#define MII_BUSY		0x00000001
#define MII_WRITE		0x00000002
#define MII_TIMEOUT_US		10000

static struct stmmac_mdio_local stmmac_mdio_local_device;

static void stmmac_mdio_clk_init(struct stmmac_mdio_local *ld)
{
	unsigned long tnkclk;

#ifdef CONFIG_TNK
	tnkclk = get_tnkclk(CFG_CLK_BUS);
#else
	tnkclk = CFG_CLK_BUS >> 1;
#endif
	/* MDC = the CSR clock divided as the GMAC's CR field says */
	if (tnkclk >= 60000000 && tnkclk <= 100000000)
		ld->csr_clk = 0;
	else if (tnkclk >= 100000000 && tnkclk <= 150000000)
		ld->csr_clk = 1;
	else if (tnkclk >= 20000000 && tnkclk <= 35000000)
		ld->csr_clk = 2;
	else if (tnkclk >= 35000000 && tnkclk <= 60000000)
		ld->csr_clk = 3;
	else if (tnkclk >= 150000000 && tnkclk <= 250000000)
		ld->csr_clk = 4;
	else if (tnkclk >= 250000000 && tnkclk <= 300000000)
		ld->csr_clk = 5;
}

/* the vendor's waits never ended without an MDIO answer: bounded here */
static int stmmac_mdio_wait(unsigned long ioaddr)
{
	int timeout = MII_TIMEOUT_US;

	while (readl(ioaddr + GMAC_GMII_ADDR) & MII_BUSY) {
		if (!--timeout)
			return -ETIMEDOUT;
		udelay(1);
	}
	return 0;
}

static int stmmac_mdio_read(struct stmmac_mdio_local *ld, int phyaddr,
			    int phyreg)
{
	unsigned long ioaddr = ld->iobase_phys;
	u16 value = ((phyaddr << 11) & 0xf800) | ((phyreg << 6) & 0x7c0) |
		    ((ld->csr_clk & 7) << 2) | MII_BUSY;

	if (stmmac_mdio_wait(ioaddr))
		return 0xffff;
	writel(value, ioaddr + GMAC_GMII_ADDR);
	if (stmmac_mdio_wait(ioaddr))
		return 0xffff;

	return readl(ioaddr + GMAC_GMII_DATA) & 0xffff;
}

static int stmmac_mdio_write(struct stmmac_mdio_local *ld, int phyaddr,
			     int phyreg, unsigned int phydata)
{
	unsigned long ioaddr = ld->iobase_phys;
	u16 value = ((phyaddr << 11) & 0xf800) | ((phyreg << 6) & 0x7c0) |
		    ((ld->csr_clk & 7) << 2) | MII_WRITE | MII_BUSY;

	if (stmmac_mdio_wait(ioaddr))
		return -ETIMEDOUT;
	writel(phydata, ioaddr + GMAC_GMII_DATA);
	writel(value, ioaddr + GMAC_GMII_ADDR);

	return stmmac_mdio_wait(ioaddr);
}

static int stmmac_mdiobus_read(struct mii_dev *bus, int addr, int devad,
			       int reg)
{
	return stmmac_mdio_read(&stmmac_mdio_local_device, addr, reg);
}

static int stmmac_mdiobus_write(struct mii_dev *bus, int addr, int devad,
				int reg, u16 val)
{
	return stmmac_mdio_write(&stmmac_mdio_local_device, addr, reg, val);
}

unsigned int get_phy_device(char *devname, unsigned char phyaddr)
{
	u32 phy_id;
	u16 id1 = 0, id2 = 0;

	miiphy_read(devname, phyaddr, MII_PHYSID1, &id1);
	miiphy_read(devname, phyaddr, MII_PHYSID2, &id2);

	phy_id = (id1 & 0xffff) << 16;
	phy_id |= (id2 & 0xffff);

	/* If the phy_id is all Fs, there is no device there */
	if (phy_id == 0xffffffff || phy_id == 0 ||
	    phy_id == 0xffff || phy_id == 0xffff0000)
		return 1;

	/* KSZ8051MNL: RMII with the 50 MHz clock, RMII override */
	if ((phy_id & 0xfffffff0) == 0x221550) {
		unsigned short reg;

		miiphy_read(devname, phyaddr, 0x1f, &reg);
		reg |= (1 << 7);
		miiphy_write(devname, phyaddr, 0x1f, reg);

		miiphy_read(devname, phyaddr, 0x16, &reg);
		reg |= (1 << 1);
		miiphy_write(devname, phyaddr, 0x16, reg);
	}

	return 0;
}

static int mdio_registered;

int stmmac_mdiobus_driver_init(void)
{
	stmmac_mdio_local_device.iobase_phys = STMMAC_GMACADDR;
	stmmac_mdio_clk_init(&stmmac_mdio_local_device);

	if (!mdio_registered) {
		struct mii_dev *bus = mdio_alloc();

		if (!bus)
			return -ENOMEM;
		bus->read = stmmac_mdiobus_read;
		bus->write = stmmac_mdiobus_write;
		snprintf(bus->name, sizeof(bus->name), "%s", GMAC0_PHY_NAME);
		if (mdio_register(bus)) {
			mdio_free(bus);
			return -EIO;
		}
		mdio_registered = 1;
	}

	if (!get_phy_device(GMAC0_PHY_NAME, GMAC0_PHY_ADDR))
		miiphy_set_current_dev(GMAC0_PHY_NAME);

	return 0;
}

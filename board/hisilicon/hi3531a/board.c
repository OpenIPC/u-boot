/*
 * Board init for the Hi3531A (dual Cortex-A9, DDR at 0x40000000).
 *
 * The vendor's board/hi3531a/board.c (Hi3521A SDK V1.0.5.0, which builds
 * the Hi3531A's U-Boot too) on this tree's Hi3521A board code; the USB host
 * as the vendor's hiusb-3531a.c starts it.
 */

#include <config.h>
#include <openipc.h>
#include <common.h>
#include <usb.h>
#include <asm/io.h>
#include <asm/global_data.h>
#include <asm/arch/platform.h>
#include <asm/mach-types.h>
#include <env.h>
#include <netdev.h>
#include <linux/delay.h>
#include <hicpu_common.h>

static int boot_media = BOOT_MEDIA_UNKNOWN;

int get_boot_media(void)
{
	return boot_media;
}

int get_text_base(void)
{
	return CONFIG_SYS_TEXT_BASE;
}

/*
 * SYSSTAT[5:4]: 00 the FMC (bit 8: 0 SPI NOR, 1 SPI NAND), 10 the parallel
 * NAND controller, 11 a PCIe slave whose host loaded it into DDR. The
 * vendor's PCIe slave start puts the two PCIe pads (IO config 0x158/0x15c)
 * into their slave function, as it does.
 */
static void boot_flag_init(void)
{
	unsigned long reg = readl(SYS_CTRL_REG_BASE + REG_SYSSTAT);

	switch (GET_SYS_BOOT_MODE(reg)) {
	case BOOT_FROM_SPI:
		if (GET_SPI_DEVICE_TYPE(reg))
			boot_media = BOOT_MEDIA_NAND;
		else
			boot_media = BOOT_MEDIA_SPIFLASH;
		break;
	case BOOT_FROM_NAND:
		boot_media = BOOT_MEDIA_NAND;
		break;
	case BOOT_FROM_PCIE_SLAVE:
		/* the vendor's BOOT_MEDIA_DDR: no flash of its own */
		boot_media = BOOT_MEDIA_UNKNOWN;
		if (GET_PCIE_SLAVE_MODE(reg)) {
			writel(0x2, IO_CONFIG_REG_BASE + 0x158);
			writel(0x2, IO_CONFIG_REG_BASE + 0x15c);
		}
		break;
	default:
		boot_media = BOOT_MEDIA_UNKNOWN;
		break;
	}
}

/*
 * The peripheral AXI clock (CRG20 peri_axi_cksel[1:0]: 01 250 MHz, 10
 * 200 MHz, else the crystal), as the vendor's get_bus_clk() reads it; the
 * SP804s run at a quarter of it.
 */
unsigned long hi3531a_bus_clk(void)
{
	switch (GET_PERI_AXI_CLK(readl(CRG_REG_BASE + REG_SOC_CRG))) {
	case PERI_CLK_250M:
		return 250000000;
	case PERI_CLK_200M:
		return 200000000;
	default:
		return 24000000;	/* XTAL */
	}
}

#ifdef CONFIG_SYS_USB_OHCI_CPU_INIT
/*
 * The USB 2.0 host's clocks, resets and PHY, as the vendor's hiusb-3531a.c
 * starts them before its OHCI: CRG76 (controller clocks and resets), CRG77
 * (PHY 0 reference clock and resets), MISC +0x90 (UTMI width, EHCI burst)
 * and the PHY's configuration port at MISC +0x94; run by the legacy OHCI
 * driver on "usb start" and undone on "usb stop" or a failed start.
 *
 * Only PHY 0 and UTMI 0: the EHCI/OHCI pair has one UTMI (CRG76 has no
 * UTMI1 bits), and the SDK starts nothing else for it, in U-Boot or in its
 * 3.10 kernel (hiusb-ehci-hi3531a.c). The second USB 2.0 PHY (CRG91,
 * REG_USB2_PHY1) belongs to the xHCI: the kernel's hiusb-xhci-hi3531a.c
 * turns its clock on with the USB 3.0 controller, which this U-Boot does
 * not start (neither does the vendor's nor XiongMai's).
 */
#define USB2_BUS_CKEN		BIT(0)
#define USB2_OHCI48M_CKEN	BIT(1)
#define USB2_OHCI12M_CKEN	BIT(2)
#define USB2_HST_PHY_CKEN	BIT(4)
#define USB2_UTMI0_CKEN		BIT(5)
#define USB2_BUS_SRST_REQ	BIT(12)
#define USB2_UTMI0_SRST_REQ	BIT(13)
#define USB2_HST_PHY_SYST_REQ	BIT(16)
#define USB2_CLKS		(USB2_BUS_CKEN | USB2_OHCI48M_CKEN | \
				 USB2_OHCI12M_CKEN | USB2_HST_PHY_CKEN | \
				 USB2_UTMI0_CKEN)
#define USB2_RESETS		(USB2_BUS_SRST_REQ | USB2_UTMI0_SRST_REQ | \
				 USB2_HST_PHY_SYST_REQ)

#define USB_PHY0_REF_CKEN	BIT(0)
#define USB_PHY0_SRST_REQ	BIT(8)
#define USB_PHY0_SRST_TREQ	BIT(9)
#define USB_PHY0_REFCLK_SEL	BIT(16)

#define WORDINTERFACE		BIT(0)
#define SS_BURST16_EN		BIT(9)
/* the PHY's configuration port: write (bit 5) 0x6 to its address 0x4 */
#define USB2_PHY_CONFIG_CLK	(BIT(5) | (0x4 << 8) | 0x6)

#define USB2_CTRL		(CRG_REG_BASE + REG_USB2_CTRL)
#define USB2_PHY0		(CRG_REG_BASE + REG_USB2_PHY0)
#define USB2_CTRL0		(MISC_REG_BASE + REG_USB2_CTRL0)
#define USB2_CTRL1		(MISC_REG_BASE + REG_USB2_CTRL1)

int usb_cpu_init(void)
{
	setbits_le32(USB2_CTRL, USB2_RESETS);
	udelay(200);

	setbits_le32(USB2_PHY0, USB_PHY0_SRST_REQ | USB_PHY0_SRST_TREQ);
	udelay(200);

	/* 8-bit UTMI, no EHCI burst16 */
	clrbits_le32(USB2_CTRL0, WORDINTERFACE | SS_BURST16_EN);
	udelay(100);

	/* the vendor's "for ssk usb storage ok" */
	mdelay(20);

	/* the PHY's reference clock, then its power-on reset released */
	setbits_le32(USB2_PHY0, USB_PHY0_REF_CKEN);
	udelay(100);
	clrbits_le32(USB2_PHY0, USB_PHY0_SRST_REQ);
	udelay(300);

	/* PHY clock configuration */
	writel(0, USB2_CTRL1);
	mdelay(200);
	setbits_le32(USB2_CTRL1, USB2_PHY_CONFIG_CLK);
	udelay(100);

	/* the USB 2.0 eye: HS pre-emphasis off */
	writel(0, USB2_CTRL1);
	udelay(10);
	writel(0x1820, USB2_CTRL1);
	udelay(100);

	/* the port, then the controller out of reset, its clocks on */
	clrbits_le32(USB2_PHY0, USB_PHY0_SRST_TREQ);
	udelay(300);
	clrsetbits_le32(USB2_CTRL, USB2_RESETS, USB2_CLKS);
	udelay(200);

	return 0;
}

int usb_cpu_stop(void)
{
	setbits_le32(USB2_PHY0, USB_PHY0_SRST_REQ | USB_PHY0_SRST_TREQ);
	udelay(100);
	clrbits_le32(USB2_PHY0, USB_PHY0_REFCLK_SEL | USB_PHY0_REF_CKEN);
	udelay(300);
	clrbits_le32(USB2_CTRL, USB2_CLKS);
	udelay(200);

	return 0;
}

int usb_cpu_init_fail(void)
{
	return usb_cpu_stop();
}
#endif

int board_eth_init(struct bd_info *bis)
{
	int rc = 0;

#ifdef CONFIG_NET_HIGMACV300
	rc = higmac_initialize(bis);
#endif
	return rc;
}

int board_early_init_f(void)
{
	return 0;
}

void reset_cpu(ulong addr)
{
	writel(0x2, SYS_CTRL_REG_BASE + REG_SC_SYSRES);
	while (1)
		;
}

int board_init(void)
{
	DECLARE_GLOBAL_DATA_PTR;

	/* uart clk from the 24 MHz crystal */
	clrsetbits_le32(CRG_REG_BASE + REG_UART_CRG, UART_CLK_SEL_MASK,
			UART_CLK_SEL(UART_CLK_24M));

	gd->bd->bi_arch_number = MACH_TYPE_HI3531A;
	gd->bd->bi_boot_params = CFG_BOOT_PARAMS;

	boot_flag_init();

	return 0;
}

int misc_init_r(void)
{
	/* before the scan: a split image clears it, so bootm checks its CRC */
	env_set("verify", "n");
	openipc_helper();

	return 0;
}

int dram_init(void)
{
	DECLARE_GLOBAL_DATA_PTR;

	gd->ram_size = openipc_ram_size();
	gd->bd->bi_dram[0].start = PHYS_SDRAM_1;
	gd->bd->bi_dram[0].size = gd->ram_size;

	return 0;
}

int timer_init(void)
{
	/*
	 * Timer 0 from the bus clock / 4, not the 3 MHz reference, as the
	 * vendor's timer.c selects it (SC_CTRL timeren0ov); the 3.10 kernel
	 * selects its own (mach-hi3531a timer.c).
	 */
	clrsetbits_le32(SYS_CTRL_REG_BASE + REG_SC_CTRL, TIMER0_CLK_SEL_MASK,
			SC_CTRL_TIMER0_CLK_SEL(TIMER_CLK_BUS));

	writel(0, CFG_TIMERBASE + REG_TIMER_CONTROL);
	writel(~0, CFG_TIMERBASE + REG_TIMER_RELOAD);
	/* 32 bit, periodic, 256 divider */
	writel(CFG_TIMER_CTRL, CFG_TIMERBASE + REG_TIMER_CONTROL);

	return 0;
}

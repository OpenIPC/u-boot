/*
 * Board init for Hi3521A and Hi3520DV300 (one die, ARMv7-a).
 *
 * The vendor's board/hi3521a/board.c (Hi3521A SDK V1.0.5.0) on this tree's
 * Hi3536 board code; the timers and USB host as the vendor kernel and the
 * vendor's hiusb-3521a.c need them.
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

static void boot_flag_init(void)
{
	unsigned long reg = readl(SYS_CTRL_REG_BASE + REG_SYSSTAT);

	switch (GET_SYS_BOOT_MODE(reg)) {
	case BOOT_FROM_SPI_NOR:
		boot_media = BOOT_MEDIA_SPIFLASH;
		break;
	case BOOT_FROM_SPI_NAND:
		boot_media = BOOT_MEDIA_NAND;
		break;
	default:
		boot_media = BOOT_MEDIA_SPIFLASH;
		break;
	}
}

/* the SYS AXI clock (PERI_CRG13 bus_cksel[13:12]); the SP804s run at 1/4 */
unsigned long hi3521a_bus_clk(void)
{
	switch (GET_SYS_AXI_CKSEL(readl(CRG_REG_BASE + PERI_CRG13))) {
	case SYS_AXI_CLK_250M:
		return 250000000;
	case SYS_AXI_CLK_202M5:
		return 202500000;
	default:
		return 24000000;	/* XTAL */
	}
}

#ifdef CONFIG_SYS_USB_OHCI_CPU_INIT
/*
 * The USB 2.0 host's clock, resets and PHY, as the vendor's hiusb-3521a.c
 * starts them before its OHCI: PERI_CRG28 (reset value 0x8e holds the PHY
 * and its ports in reset), PERI_USB (MISC +0x50) and the PHY's trim word
 * (MISC +0x54); run by the legacy OHCI driver on "usb start" and undone on
 * "usb stop" or a failed start.
 */
#define USB_CKEN		BIT(7)
#define USB_CTRL_UTMI1_REQ	BIT(6)
#define USB_CTRL_UTMI0_REQ	BIT(5)
#define USB_CTRL_HUB_REQ	BIT(4)
#define USBPHY_PORT1_TREQ	BIT(3)
#define USBPHY_PORT0_TREQ	BIT(2)
#define USBPHY_REQ		BIT(1)
#define USB_AHB_SRST_REQ	BIT(0)
#define PERI_USB		(MISC_REG_BASE + REG_USB2_CTRL0)
#define WORDINTERFACE		BIT(0)
#define SS_BURST16_EN		BIT(9)
#define USBOVR_P_CTRL		BIT(17)
#define MISC_USB		(MISC_REG_BASE + REG_USB2_CTRL1)

int usb_cpu_init(void)
{
	void __iomem *crg = (void __iomem *)(CRG_REG_BASE + REG_USB2_CTRL);

	setbits_le32(crg, USB_CKEN);
	udelay(100);

	/* 8-bit UTMI, no EHCI burst16, port power from the controller */
	clrsetbits_le32(PERI_USB, WORDINTERFACE | SS_BURST16_EN, USBOVR_P_CTRL);
	udelay(100);

	clrbits_le32(crg, USBPHY_REQ);
	udelay(300);

	writel(0x406, MISC_USB);
	udelay(10);
	writel(0x426, MISC_USB);
	mdelay(8);

	clrbits_le32(crg, USBPHY_PORT0_TREQ | USBPHY_PORT1_TREQ);
	udelay(300);

	clrbits_le32(crg, USB_CTRL_UTMI0_REQ | USB_CTRL_UTMI1_REQ |
		     USB_CTRL_HUB_REQ | USB_AHB_SRST_REQ);
	udelay(200);

	/* the vendor's usb_lowlevel_init() lets the PHY settle a second */
	mdelay(1000);

	return 0;
}

int usb_cpu_stop(void)
{
	clrsetbits_le32(CRG_REG_BASE + REG_USB2_CTRL, USB_CKEN,
			USB_CTRL_UTMI1_REQ | USB_CTRL_UTMI0_REQ |
			USB_CTRL_HUB_REQ | USBPHY_PORT1_TREQ |
			USBPHY_PORT0_TREQ | USBPHY_REQ | USB_AHB_SRST_REQ);
	udelay(100);
	setbits_le32(PERI_USB, WORDINTERFACE | SS_BURST16_EN | USBOVR_P_CTRL);
	udelay(100);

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
	clrsetbits_le32(CRG_REG_BASE + REG_UART_CRG, UART_CKSEL_MASK,
			UART_CKSEL_24M);

	gd->bd->bi_arch_number = MACH_TYPE_HI3521A;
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
	 * All eight SP804 timers from the bus clock / 4, not the 3 MHz
	 * reference (SC_CTRL timeren0ov..timeren7ov): the vendor's 3.10
	 * kernel clocks its SP804s at get_bus_clk() / 4 and never sets them
	 * itself; at 3 MHz its time would run ~20 times slow.
	 */
	setbits_le32(SYS_CTRL_REG_BASE + REG_SC_CTRL, SC_CTRL_TIMERS_BUS_CLK);

	writel(0, CFG_TIMERBASE + REG_TIMER_CONTROL);
	writel(~0, CFG_TIMERBASE + REG_TIMER_RELOAD);
	/* 32 bit, periodic, 256 divider */
	writel(CFG_TIMER_CTRL, CFG_TIMERBASE + REG_TIMER_CONTROL);

	return 0;
}

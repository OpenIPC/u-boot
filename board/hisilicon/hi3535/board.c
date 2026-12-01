// SPDX-License-Identifier: GPL-2.0+
/*
 * Board init for Hi3535 (Cortex-A9), after the vendor's board/hi3535/board.c
 * of its U-Boot 2010.06 (Hi3535_SDK_V2.0.3.0).
 */

#include <config.h>
#include <openipc.h>
#include <common.h>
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

/* SYSSTAT[5:4]: 0 SPI NOR, 1 DDR (loaded by a debugger), else NAND */
static void boot_flag_init(void)
{
	switch ((readl(SYS_CTRL_REG_BASE + REG_SYSSTAT) >> 4) & 0x3) {
	case 0x0:
		boot_media = BOOT_MEDIA_SPIFLASH;
		break;
	case 0x1:
		boot_media = BOOT_MEDIA_UNKNOWN;
		break;
	default:
		boot_media = BOOT_MEDIA_NAND;
		break;
	}
}

/*
 * USB 2.0 host: clock on, the PHY and controller out of reset, the UTMI
 * interface selected (the vendor's hiusb-3535.c, before its OHCI starts).
 */
#define PERI_CRG46		(CRG_REG_BASE + 0xb8)
#define PERI_USB		(MIPS_REG_BASE + 0x78)

static void usb_clk_on(void)
{
	u32 reg;

	reg = readl(PERI_CRG46);
	reg |= 1 << 7;			/* USB_CKEN */
	reg &= ~0x7f;			/* UTMI1/0, hub, PHY port 1/0, PHY, AHB resets */
	writel(reg, PERI_CRG46);
	udelay(100);

	reg = readl(PERI_USB);
	reg |= 1 << 3;			/* ULPI_BYPASS_EN */
	reg &= ~(1 << 0);		/* WORDINTERFACE: 8-bit UTMI */
	reg &= ~(1 << 9);		/* SS_BURST16_EN off */
	reg &= ~(1 << 17);		/* USBOVR_P_CTRL */
	writel(reg, PERI_USB);
	udelay(100);
}

/* GbE: the TOE's two GMACs (drivers/net/histmmac) */
/*
 * PERI_CRG50 (CRG 0xc8, the data sheet): the TOE's clock, bus clock and
 * both GMAC interface clocks on (bits 1/3/5/7), their soft resets released
 * (bits 0/2/4/6). Its reset value, 0xaa, is that already; set it anyway in
 * case a loader before U-Boot left the TOE gated or in reset. Bit 11, the
 * TOE clock select that histmmac reads, is kept.
 */
#define PERI_CRG50		(CRG_REG_BASE + 0xc8)
#define TOE_CKEN		0xaa
#define TOE_SRST		0x55

int board_eth_init(struct bd_info *bis)
{
	writel((readl(PERI_CRG50) | TOE_CKEN) & ~TOE_SRST, PERI_CRG50);
	return stmmac_initialize(bis);
}

int board_early_init_f(void)
{
	return 0;
}

void reset_cpu(ulong addr)
{
	/* any value written to SC_SYSRES resets the chip */
	writel(0x12345678, SYS_CTRL_REG_BASE + REG_SC_SYSRES);
	while (1)
		;
}

int board_init(void)
{
	DECLARE_GLOBAL_DATA_PTR;

	/* UART clock from the APB bus */
	writel(readl(CRG_REG_BASE + PERI_CRG57) & ~UART_CKSEL_APB,
	       CRG_REG_BASE + PERI_CRG57);

	gd->bd->bi_arch_number = MACH_TYPE_HI3535;
	gd->bd->bi_boot_params = CFG_BOOT_PARAMS;

	boot_flag_init();
	usb_clk_on();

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
	 * Clock timers 0-3 from the bus clock, not the 3 MHz reference
	 * (SC_CTRL TIMEREN0OV/1OV/2OV), as the vendor's timer_init does.
	 */
	writel(readl(SYS_CTRL_REG_BASE + REG_SC_CTRL) |
	       (1 << 16) | (1 << 18) | (1 << 20),
	       SYS_CTRL_REG_BASE + REG_SC_CTRL);

	writel(0, CFG_TIMERBASE + REG_TIMER_CONTROL);
	writel(~0, CFG_TIMERBASE + REG_TIMER_RELOAD);
	/* 32 bit, periodic, 256 divider */
	writel(CFG_TIMER_CTRL, CFG_TIMERBASE + REG_TIMER_CONTROL);

	return 0;
}

/*
 * Board init for Hi3521DV100 and Hi3520DV400 (ARMv7-a), one die: the
 * vendor's hi3521d and hi3520dv400 board files differ in the machine
 * number only, and both numbers are 8000.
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
	unsigned long reg;

	/* uart clk from 24M */
	reg = readl(CRG_REG_BASE + REG_UART_CRG);
	reg &= ~UART_CLK_SEL_MASK;
	reg |= UART_CLK_SEL(UART_CLK_24M);
	writel(reg, CRG_REG_BASE + REG_UART_CRG);

	gd->bd->bi_arch_number = MACH_TYPE_HI3521D;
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
	unsigned long reg;

	/* timer 0 counts the 3 MHz reference, as the vendor's timer_init() */
	reg = readl(SYS_CTRL_REG_BASE + REG_SC_CTRL);
	reg &= ~TIMER0_CLK_SEL_MASK;
	reg |= SC_CTRL_TIMER0_CLK_SEL(TIMER_CLK_3M);
	writel(reg, SYS_CTRL_REG_BASE + REG_SC_CTRL);

	writel(0, CFG_TIMERBASE + REG_TIMER_CONTROL);
	writel(~0, CFG_TIMERBASE + REG_TIMER_RELOAD);
	/* 32 bit, periodic, 256 divider */
	writel(CFG_TIMER_CTRL, CFG_TIMERBASE + REG_TIMER_CONTROL);

	return 0;
}

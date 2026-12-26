/*
 * Copyright (c) HiSilicon (Shanghai) Technologies Co., Ltd. 2020-2023. All rights reserved.
 */

#include <config.h>
#include <common.h>
#include <asm/io.h>
#include <asm/arch/platform.h>
#include <spi_flash.h>
#include <nand.h>
#include <netdev.h>
#include <mmc.h>
#include <sdhci.h>
#include <asm/armv8/mmu.h>
#include <asm/system.h>
#include <command.h>
#include <cpu_common.h>
#include <cpu_func.h>
#include <asm/mach-types.h>
#include <serial.h>
#include <linux/mtd/mtd.h>
#include <linux/delay.h>
#include <fdt_support.h>
#include <openipc.h>
#include <env_internal.h>
#if CONFIG_IS_ENABLED(CMD_TIMESTAMP)
#include "cmd_timestamp.h"
#endif

static struct mm_region hi3519dv500_mem_map[] = {
	{
		.virt = 0x0UL,
		.phys = 0x0UL,
		.size = 0x05000000UL,
		.attrs = PTE_BLOCK_MEMTYPE(MT_DEVICE_NGNRNE) |
			PTE_BLOCK_NON_SHARE
	},
	{
		.virt = 0x05000000UL,
		.phys = 0x05000000UL,
		.size = 0x40000000UL - 0x05000000UL,
		.attrs = PTE_BLOCK_MEMTYPE(MT_DEVICE_NGNRNE) |
			PTE_BLOCK_NON_SHARE | PTE_BLOCK_PXN | PTE_BLOCK_UXN
	},
	{
		.virt = 0x40000000UL,
		.phys = 0x40000000UL,
		.size = 0x200000000UL, /* PHYS_SDRAM_1_SIZE */
		.attrs = PTE_BLOCK_MEMTYPE(MT_NORMAL) |
			PTE_BLOCK_INNER_SHARE
	},
	{
		/* List terminator */
		0,
	}
};

struct mm_region *mem_map = hi3519dv500_mem_map;
static int boot_media = BOOT_MEDIA_UNKNOWN;

#if defined(CONFIG_SHOW_BOOT_PROGRESS)
void show_boot_progress(int progress)
{
	printf("Boot reached stage %d\n", progress);
}
#endif

#define COMP_MODE_ENABLE ((unsigned int)0x0000EAEF)

static inline void delay(unsigned long loops)
{
	__asm__ volatile ("1:\n"
			"subs %0, %1, #1\n"
			"bne 1b" : "=r" (loops) : "0" (loops));
}

/* get uboot start media. */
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
	unsigned int regval, boot_mode;

	/* get boot mode */
	regval = __raw_readl(SYS_CTRL_REG_BASE + REG_SYSSTAT);
	boot_mode = get_sys_boot_mode(regval);

	switch (boot_mode) {
		/* [3:2] 00b - boot from Spi Nor device */
	case BOOT_FROM_SPI:
		boot_media = BOOT_MEDIA_SPIFLASH;
		break;
	/* [3:2] 01b - boot from Spi Nand device */
	case BOOT_FROM_SPI_NAND:
		boot_media = BOOT_MEDIA_NAND;
		break;
	/* [3:2] 10b - boot from Nand device */
	case BOOT_FROM_NAND:
		boot_media = BOOT_MEDIA_NAND;
		break;
	/* [3:2] 11b - boot from emmc */
	case BOOT_FROM_EMMC:
		boot_media = BOOT_MEDIA_EMMC;
		break;
	default:
			boot_media = BOOT_MEDIA_UNKNOWN;
			break;
	}
}

int board_early_init_f(void)
{
	return 0;
}

#define UBOOT_DATA_ADDR     0x41000000UL
#define UBOOT_DATA_SIZE     0x80000UL
#if (CONFIG_AUTO_UPDATE == 1)
int data_to_spiflash(void)
{
	static struct spi_flash *flash = NULL;
	void *buf = NULL;
	int spi_flash_erase_ret;
	ssize_t val;

	/* 0:bus  0:cs  1000000:max_hz  0x3:spi_mode */
	flash = spi_flash_probe(0, 0, 1000000, 0x3);
	if (!flash) {
		printf("Failed to initialize SPI flash\n");
		return -1;
	}

	/* erase the address range. */
	printf("Spi flash erase...\n");
	spi_flash_erase_ret = spi_flash_erase(flash, NUM_0, UBOOT_DATA_SIZE);
	if (spi_flash_erase_ret) {
		printf("SPI flash sector erase failed\n");
		return 1;
	}

	buf = map_physmem((unsigned long)UBOOT_DATA_ADDR,
			UBOOT_DATA_SIZE, MAP_WRBACK);
	if (!buf) {
		puts("Failed to map physical memory\n");
		return 1;
	}

	/* copy the data from RAM to FLASH */
	printf("Spi flash write...\n");
	val = flash->write(flash, NUM_0, UBOOT_DATA_SIZE, buf);
	if (val) {
		printf("SPI flash write failed, return %zd\n", val);
		unmap_physmem(buf, UBOOT_DATA_SIZE);
		return 1;
	}

	unmap_physmem(buf, UBOOT_DATA_SIZE);
	return 0; /* 0:success */
}

int data_to_nandflash(void)
{
	struct mtd_info *nand_flash = NULL;
	void *buf = NULL;
	size_t length = UBOOT_DATA_SIZE;
	int val;

	nand_flash = nand_info[0];

	printf("Nand flash erase...\n");
	val = nand_erase(nand_flash, 0, UBOOT_DATA_SIZE);
	if (val) {
		printf("Nand flash erase failed\n");
		return 1;
	}

	buf = map_physmem((unsigned long)UBOOT_DATA_ADDR,
			UBOOT_DATA_SIZE, MAP_WRBACK);
	if (!buf) {
		puts("Failed to map physical memory\n");
		return 1;
	}

	printf("Nand flash write...\n");
	val = nand_write(nand_flash, 0, &length, buf);
	if (val) {
		printf("Nand flash write failed, return %d\n", val);
		unmap_physmem(buf, UBOOT_DATA_SIZE);
		return 1;
	}

	unmap_physmem(buf, UBOOT_DATA_SIZE);
	return 0;
}

int data_to_emmc(void)
{
	struct mmc *mmc = find_mmc_device(0);
	void *buf = NULL;

	if (!mmc)
		return 1;

	(void)mmc_init(mmc);

	buf = map_physmem((unsigned long)UBOOT_DATA_ADDR,
			UBOOT_DATA_SIZE, MAP_WRBACK);
	if (!buf) {
		puts("Failed to map physical memory\n");
		return 1;
	}

	printf("MMC write...\n");
	blk_dwrite(mmc_get_blk_desc(mmc), 0, (UBOOT_DATA_SIZE >> NUM_9), buf);
	unmap_physmem(buf, UBOOT_DATA_SIZE);
	return 0;
}

int save_bootdata_to_flash(void)
{
	unsigned int sd_update_flag;

	sd_update_flag = readl(REG_BASE_SCTL + REG_SC_GEN4);
	if (sd_update_flag == START_MAGIC) {
		int ret;
#if defined(CONFIG_FMC)
		if (boot_media == BOOT_MEDIA_SPIFLASH) {
			ret = data_to_spiflash();
			if (ret != 0)
				return ret;
		}
		if (boot_media == BOOT_MEDIA_NAND) {
			ret = data_to_nandflash();
			if (ret != 0)
				return ret;
		}
#endif
#if defined(CONFIG_MMC)
		if (boot_media == BOOT_MEDIA_EMMC) {
			ret = data_to_emmc();
			if (ret != 0)
				return ret;
		}
#endif

		printf("update success!\n");
	}

	return 0;
}

int is_bare_program(void)
{
	return 1;
}
#endif /* CONFIG_AUTO_UPDATE */

int auto_update_flag = 0;
int bare_chip_program = 0;

#define REG_BASE_GPIO0          0x11090000
#define GPIO0_0_DATA_OFST       0x4
#define GPIO_DIR_OFST		0x400
#define PROC_TIME_OUT           100
#define PROC_LOOP               5
#define DOWNLOAD_FLAG           0x1f
#define ACK     		0xAA

/* Connect to TOOLS */
int uart_self_boot_check(void)
{
	uint32_t count, i;
	unsigned char cr;

	for (count = 0; count < PROC_LOOP; ++count) {
		for (i = 0; i < PROC_LOOP; i++)
			serial_putc((unsigned char) DOWNLOAD_FLAG);

		uint32_t timer_count = 0;
		while (timer_count < PROC_TIME_OUT) {
			if (serial_tstc()) {
				cr = (unsigned char)serial_getc();
				if (cr == ACK)
					return 1;
			}
			timer_count++;
			udelay(100); /* delay 100 us */
		}
	}
	serial_putc((unsigned char) '\n');

	return 0;
}

/* return the flag for usb/sd update */
int check_usb_sd_update_flag(void)
{
	u32 flag;

	writel(0x0, REG_BASE_GPIO0 + GPIO_DIR_OFST);

	flag = readl(REG_BASE_GPIO0 + GPIO0_0_DATA_OFST);
	if (!flag) {
		mdelay(10); /* delay 10 ms */
		flag = readl(REG_BASE_GPIO0 + GPIO0_0_DATA_OFST);
		if (!flag) {
			mdelay(10); /* delay 10 ms */
			flag = readl(REG_BASE_GPIO0 + GPIO0_0_DATA_OFST);
		}
	}

	return (!flag);
}

void set_bootloader_download_process_flag(void)
{
	uint32_t channel_type;

	if (readl(REG_START_FLAG) == START_MAGIC)
		return;

	channel_type = readl(REG_BASE_SCTL + REG_DATA_CHANNEL_TYPE);
	switch (channel_type) {
	case BOOT_SEL_PCIE:
		return;
	default:
		break;
	}

	/* set download flag */
	if (uart_self_boot_check()) {
		writel(START_MAGIC, REG_START_FLAG);
		return;
	}
#if 1
	if (check_usb_sd_update_flag()) {
		writel(START_MAGIC, REG_START_FLAG);
		writel(SELF_BOOT_TYPE_USBDEV, SYS_CTRL_REG_BASE + REG_SC_GEN9);
		return;
	}
#endif
}

int is_auto_update(void)
{
#if (CONFIG_AUTO_SD_UPDATE == 1) || (CONFIG_AUTO_USB_UPDATE == 1)
	/* to add some judgement if neccessary */
	unsigned int  val[NUM_3];

	writel(0, REG_BASE_GPIO0 + GPIO_DIR_OFST);

	val[NUM_0] = readl(REG_BASE_GPIO0 + GPIO0_0_DATA_OFST);
	if (val[NUM_0])
		return 0;

	udelay(10000); /* delay 10000 us */
	val[NUM_1] = readl(REG_BASE_GPIO0 + GPIO0_0_DATA_OFST);
	udelay(10000); /* delay 10000 us */
	val[NUM_2] = readl(REG_BASE_GPIO0 + GPIO0_0_DATA_OFST);
	udelay(10000); /* delay 10000 us */

	if (val[NUM_0] == val[NUM_1] && val[NUM_1] == val[NUM_2] && val[NUM_0] == NUM_0)
		return 1;    /* update enable */
	else
		return 0;

#else
	return 0;
#endif
}

/* SYSSTAT describes the installed flash. GSL records UART downloads separately. */
static bool dv500_uart_boot(void)
{
	return IS_ENABLED(CONFIG_ENV_IS_NOWHERE) &&
	       readl(REG_BASE_SCTL + REG_DATA_CHANNEL_TYPE) == BOOT_SEL_UART;
}

#ifdef CONFIG_ENV_IS_NOWHERE
enum env_location env_get_location(enum env_operation op, int prio)
{
	/* Expose only one backend, even if the flash environment is invalid. */
	if (prio)
		return ENVL_UNKNOWN;

	return dv500_uart_boot() ? ENVL_NOWHERE : arch_env_get_location(op, prio);
}
#endif

int misc_init_r(void)
{
	if (dv500_uart_boot()) {
		/* Leave the UART console ready for a RAM FIT, without recovery. */
		env_set("bootdelay", "-1");
		env_set("bootcmd", NULL);
		env_set("bootlimit", NULL);
		env_set("verify", "yes");
		/* Bound both FDT and initrd relocation to the first 128 MiB. */
		env_set("bootm_size", "0x08000000");
		return env_set("bootargs", "console=" OPENIPC_CONSOLE
#ifdef CONFIG_SIP_K585K5
			       " mem=" OPENIPC_OSMEM " osmem=" OPENIPC_OSMEM " mmz_allocator=ot"
#endif
			       " clk_ignore_unused rdinit=/init panic=0");
	}

	/* before the scan: a split image clears it, so bootm checks its CRC */
	env_set("verify", "n");
	openipc_helper();
#ifdef CONFIG_RANDOM_ETHADDR
	random_init_r();
#endif

#if (CONFIG_AUTO_UPDATE == 1)
	/* auto update flag */
	if (is_auto_update())
		auto_update_flag = 1;
	else
		auto_update_flag = 0;

	/* bare chip program flag */
	if (is_bare_program())
		bare_chip_program = 1;
	else
		bare_chip_program = 0;

#ifdef CFG_MMU_HANDLEOK
	dcache_stop();
#endif

#ifdef CFG_MMU_HANDLEOK
	dcache_start();
#endif

#endif /* CONFIG_AUTO_UPDATE */

#if (CONFIG_AUTO_UPDATE == 1)
	if (auto_update_flag)
		do_auto_update();
	if (bare_chip_program && !auto_update_flag)
		save_bootdata_to_flash();
#endif
	set_bootloader_download_process_flag();
	return 0;
}

int board_init(void)
{
	DECLARE_GLOBAL_DATA_PTR;

	gd->bd->bi_arch_number = MACH_TYPE_HI3519DV500;
	gd->bd->bi_boot_params = CFG_BOOT_PARAMS;

	boot_flag_init();

	return 0;
}

int dram_init(void)
{
	DECLARE_GLOBAL_DATA_PTR;

	gd->ram_size = openipc_ram_size();
	return 0;
}

void reset_cpu(void)
{
	writel(0x12345678, REG_BASE_SCTL + REG_SC_SYSRES);
	while (1);
}

int timer_init(void)
{
	/*
	 *  *Under uboot, 0xffffffff is set to load register,
	 *   * timer_clk = BUSCLK/2/256.
	 *    * e.g. BUSCLK = 50M, it will roll back after 0xffffffff/timer_clk
	 *     * = 43980s = 12hours
	 *      */
	__raw_writel(0, CFG_TIMERBASE + REG_TIMER_CONTROL);
	__raw_writel(~0, CFG_TIMERBASE + REG_TIMER_RELOAD);

	/* 32 bit, periodic */
	__raw_writel(CFG_TIMER_CTRL, CFG_TIMERBASE + REG_TIMER_CONTROL);

	return 0;
}

#if defined(CONFIG_OF_BOARD_SETUP)
int ft_board_setup(void *blob, struct bd_info *bd)
{
	int chosen;

	/*
	 * The device tree in the FIT kernels this board shipped with claims an
	 * initrd at 0x60000040..0x61000000, a vendor leftover past the end of
	 * 512 MiB of DRAM. No ramdisk is loaded, so the kernel unpacks garbage
	 * from there and dies before its console comes up. Drop the claim;
	 * fdt_initrd() puts the real one back when a ramdisk is loaded.
	 */
	chosen = fdt_path_offset(blob, "/chosen");
	if (chosen >= 0) {
		fdt_delprop(blob, chosen, "linux,initrd-start");
		fdt_delprop(blob, chosen, "linux,initrd-end");
	}

	/*
	 * The bottom of DRAM is the secure loader's: its DTB slot, the secondary
	 * core's stub and BL31 (0x40010000, 128 KB) up to 0x40030000, which is
	 * where the vendor DTB's /memory starts. bootm's memory fixup restates
	 * /memory from 0x40000000, so keep Linux off it here: BL31 answers the
	 * kernel's PSCI calls from there (bl31_handoff.c).
	 */
	if (fdt_add_mem_rsv(blob, 0x40000000, 0x30000) < 0)
		puts("cannot reserve the secure loader's DRAM in the DTB\n");

	return 0;
}
#endif

int gmac_initialize(struct bd_info const *bis);

int board_eth_init(struct bd_info *bis)
{
	int rc = 0;

#ifdef CONFIG_GMACV300_ETH
	rc = gmac_initialize(bis);
#endif
	return rc;
}

#ifdef CONFIG_GENERIC_MMC
int board_mmc_init(struct bd_info *bis)
{
	int ret = 0;

#ifdef CONFIG_MMC_SDHCI

	int dev_num = 0;

#ifndef CONFIG_FMC
	ret = sdhci_add_port(0, EMMC_BASE_REG, MMC_TYPE_MMC);
	if (!ret) {
		ret = bsp_mmc_init(dev_num);
		if (ret)
			printf("No EMMC device found !\n");
	}
	dev_num++;
#endif

	/*
	 * The SD slot. A NOR camera registers it at every boot: OpenIPC's
	 * recovery (common/openipc.c firmware_recovery) reads the card before
	 * the flash is scanned, button or not. Otherwise, as the vendor's SD
	 * update has it, only with the update button held.
	 */
#if defined(CONFIG_FMC) || defined(CONFIG_AUTO_SD_UPDATE)
	if (IS_ENABLED(CONFIG_FMC) || is_auto_update()) {
		ret = sdhci_add_port(1, SDIO0_BASE_REG, MMC_TYPE_SD);
		if (ret)
			return ret;

		ret = bsp_mmc_init(dev_num);
		if (ret)
			printf("No SD device found !\n");
	}
#endif
#endif

	return ret;
}
#endif

#if CONFIG_IS_ENABLED(CMD_TIMESTAMP)
unsigned int timestamp_sram_record(void)
{
	unsigned int count = 0;
	bool ret = false;

	ret = timestamp_record_once_sram(count, SYS_CNT_BOOTROM_START_OFFSET, "bootrom_start", __LINE__);
	if (!ret) {
		printf("can't record SYS_CNT_BOOTROM_START_OFFSET\n");
		return count;
	}
	count++;

	ret = timestamp_record_once_sram(count, SYS_CNT_BOOTROM_END_OFFSET, "bootrom_end", __LINE__);
	if (!ret) {
		printf("can't record SYS_CNT_BOOTROM_END_OFFSET\n");
		return count;
	}
	count++;

	ret = timestamp_record_once_sram(count, SYS_CNT_GSL_START_OFFSET, "gsl_start", __LINE__);
	if (!ret) {
		printf("can't record SYS_CNT_GSL_START_OFFSET\n");
		return count;
	}
	count++;

	ret = timestamp_record_once_sram(count, SYS_CNT_UBOOT_START_OFFSET, "uboot_start", __LINE__);
	if (!ret) {
		printf("can't record SYS_CNT_UBOOT_START_OFFSET\n");
		return count;
	}
	count++;

	return count;
}
#endif

static int do_watch_dog_reset(struct cmd_tbl *cmdtp, int flag, int argc, char * const argv[])
{
	unsigned int reg_val = 0;

	printf("watch dog reset ...\n");
	mdelay(10); /* delay 10 ms */
	writel(WATCH_DOG_LOAD_VAL, REG_BASE_WATCH_DOG);
	reg_val = readl((uintptr_t)WATCH_DOG_CONTROL);
	reg_val |= WATCH_DOG_ENABLE;
	writel(reg_val, WATCH_DOG_CONTROL);

	return 0;
}

U_BOOT_CMD(
	dog_reset, CONFIG_SYS_MAXARGS, 0, do_watch_dog_reset,
	"watchdog reset system",
	"watchdog reset \n"
);

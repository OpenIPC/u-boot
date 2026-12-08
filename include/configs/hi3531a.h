/*
 * Hi3531A: dual Cortex-A9 DVR/NVR SoC, DDR from 0x40000000 (up to 3 GiB).
 * From the vendor's include/configs/hi3531a.h (Hi3521A SDK V1.0.5.0, U-Boot
 * 2010.06), on this tree's hi3521a port.
 */
#ifndef __HI3531A_H
#define __HI3531A_H

#include <linux/sizes.h>
#include <asm/arch/platform.h>

#define CONFIG_HI3531A

/* First stage: where the boot ROM maps each boot device */
#define FMC_TEXT_ADRS               (FMC_MEM_BASE)
#define NFC_TEXT_ADRS               (NFC_MEM_BASE)
#define MEM_BASE_DDR                (DDR_MEM_BASE)

#define CONFIG_SYS_CACHELINE_SIZE   64

/* Physical Memory Map: DDR from 0x40000000, up to 3 GiB */
#define CONFIG_SYS_TEXT_BASE        0x40800000

#define CONFIG_NR_DRAM_BANKS        1
#define PHYS_SDRAM_1                DDR_MEM_BASE
#define PHYS_SDRAM_1_SIZE           0xc0000000
#define CONFIG_SYS_SDRAM_BASE       PHYS_SDRAM_1
/* get_ram_size() takes a signed long: it probes at most 1 GiB */
#define OPENIPC_RAM_MAX_SIZE        0x40000000

#define CONFIG_SYS_INIT_SP_ADDR     (CONFIG_SYS_TEXT_BASE - 0x100000)

#define CONFIG_SYS_GBL_DATA_SIZE    128
#define CONFIG_STACKSIZE            (128 * 1024)

#define CFG_BOOT_PARAMS             (PHYS_SDRAM_1 + 0x100)

/* Timer */
#define CFG_TIMERBASE               TIMER0_REG_BASE
#define CFG_TIMER_CTRL              0xCA
/* the timers run at the bus clock / 4 (board.c timer_init) */
#ifndef __ASSEMBLY__
unsigned long hi3531a_bus_clk(void);
#endif
#define CONFIG_SYS_TIMER_RATE       (hi3531a_bus_clk() / 4 / 256)
#define CONFIG_SYS_TIMER_COUNTER    (CFG_TIMERBASE + REG_TIMER_VALUE)
#define CONFIG_SYS_TIMER_COUNTS_DOWN

/* PL011 Serial Configuration */
#define CONFIG_PL011_CLOCK          24000000
#define CONFIG_PL01x_PORTS          {(void *)UART0_REG_BASE}
#define CONFIG_CUR_UART_BASE        UART0_REG_BASE

/* FMC SPI Flash Controller */
#ifdef CONFIG_FMC
#define CONFIG_FMC_REG_BASE         FMC_REG_BASE
#define CONFIG_FMC_BUFFER_BASE      FMC_MEM_BASE
#define CONFIG_FMC_MAX_CS_NUM       2
#endif
#ifdef CONFIG_FMC_SPI_NOR
#define CONFIG_SPI_NOR_MAX_CHIP_NUM 1
#define CONFIG_SPI_NOR_QUIET_TEST
#endif
#ifdef CONFIG_FMC_SPI_NAND
#define CONFIG_SPI_NAND_MAX_CHIP_NUM    1
#define CONFIG_SYS_MAX_NAND_DEVICE  CONFIG_SPI_NAND_MAX_CHIP_NUM
#define CONFIG_SYS_NAND_MAX_CHIPS   CONFIG_SPI_NAND_MAX_CHIP_NUM
#define CONFIG_SYS_NAND_BASE        FMC_MEM_BASE
#endif

/* Environment */
#define CONFIG_ENV_OFFSET           0x40000
#define CONFIG_ENV_SIZE             0x10000
#ifdef CONFIG_FMC_SPI_NOR
#define CONFIG_ENV_IS_IN_SPI_FLASH
#define CONFIG_ENV_SECT_SIZE        0x10000
#endif

#define CONFIG_SYS_FAULT_ECHO_LINK_DOWN

/* HIGMAC gigabit ethernet: one port, RGMII PHY at 1 (vendor hi3531a.h) */
#ifdef CONFIG_NET_HIGMACV300
#define CONFIG_GMAC_NUMS                    1
#define HIGMAC0_IOBASE                      GSF_REG_BASE
#define CONFIG_HIGMAC_PHY0_ADDR             1
#define CONFIG_HIGMAC_PHY0_INTERFACE_MODE   2
#define CONFIG_HIGMAC_DESC_NUM              64
/* this GMAC's descriptors are 4 words (16 bytes), as the vendor U-Boot has it */
#define CONFIG_HIGMAC_DESC_4_WORD
#endif

/* USB 2.0 host: OHCI (board.c starts its clocks and PHY) */
#ifdef CONFIG_USB_OHCI_NEW
#define CONFIG_SYS_USB_OHCI_REGS_BASE   HIUSB_OHCI_BASE
#define CONFIG_SYS_USB_OHCI_SLOT_NAME   "hiusb-ohci"
#endif

/*
 * Linux's share of DRAM. The vendor's boards give the OS about 100M
 * (XiongMai's AHB7016T-MH-V2: mem=104M); 128M, as on the Hi3536 V100, leaves
 * room for the MPP modules' kernel allocations.
 */
#define OPENIPC_OSMEM               "128M"

#include "openipc-hisilicon.h"

#endif /* __HI3531A_H */

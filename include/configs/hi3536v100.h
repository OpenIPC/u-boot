/*
 * Hi3536 V100: quad Cortex-A17 (this U-Boot) and a Cortex-A7 the SDK's
 * dual-CPU builds boot from it. Not the Hi3536DV100 or Hi3536CV100, which are
 * other dies with a single A7 (include/configs/hi3536dv100.h, hi3536cv100.h).
 * From the Hi3536 SDK V2.0.2.0 U-Boot 2010.06 (include/configs/hi3536.h).
 */
#ifndef __HI3536V100_H
#define __HI3536V100_H

#include <linux/sizes.h>
#include <asm/arch/platform.h>

#define CONFIG_HI3536V100

/* First stage: where the boot ROM maps each boot device */
#define SF_TEXT_ADRS                (SFC_MEM_BASE)
#define SNAND_TEXT_ADRS             (SPI_NAND_MEM_BASE)
#define NAND_TEXT_ADRS              (NAND_MEM_BASE)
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

/*
 * The A17's AXI clock (CRG12[1:0]) is what the SDK's tables set: 1 = 300,
 * 2 = 250 (the DMEB tables), 3 and 0 = 200 MHz, as the SDK kernel reads it.
 * The APB is half of it; it clocks
 * the timers (SC_CTRL picks the bus clock in timer_init) and, once
 * board_init selects it, the UART.
 */
#define HI3536_BUS_CLK ({ \
	unsigned long __s = readl(REG_CRG12_OFFSET) & 0x3; \
	__s == 1 ? 300000000 : __s == 2 ? 250000000 : 200000000; })
#define HI3536_APB_CLK              (HI3536_BUS_CLK / 2)

/* Timer */
#define CFG_TIMERBASE               TIMER0_REG_BASE
#define CFG_TIMER_CTRL              0xCA
#define CONFIG_SYS_TIMER_RATE       (HI3536_APB_CLK / 256)
#define CONFIG_SYS_TIMER_COUNTER    (CFG_TIMERBASE + REG_TIMER_VALUE)
#define CONFIG_SYS_TIMER_COUNTS_DOWN

/* PL011 Serial Configuration */
#define CONFIG_PL011_CLOCK          HI3536_APB_CLK
#define CONFIG_PL01x_PORTS          {(void *)UART0_REG_BASE}
#define CONFIG_CUR_UART_BASE        UART0_REG_BASE

/* SFC350 SPI NOR controller */
#ifdef CONFIG_HISFC350_SPI_NOR
#define CONFIG_HISFC350_REG_BASE_ADDRESS    SFC_REG_BASE
#define CONFIG_HISFC350_BUFFER_BASE_ADDRESS SFC_MEM_BASE
#define CONFIG_HISFC350_PERIPHERY_REGBASE   CRG_REG_BASE
#define CONFIG_HISFC350_CHIP_NUM            2
#define CONFIG_SPI_NOR_MAX_CHIP_NUM         1
#define CONFIG_SPI_NOR_QUIET_TEST
#endif

/* Environment */
#define CONFIG_ENV_OFFSET           0x40000
#define CONFIG_ENV_SIZE             0x10000
#define CONFIG_ENV_SECT_SIZE        0x10000

#define CONFIG_SYS_FAULT_ECHO_LINK_DOWN

/* STMMAC: GMAC0/1 and their DMA, RGMII PHYs at 1 and 2, reset by GPIO6_5 */
#ifdef CONFIG_NET_STMMAC_HI3536
#define CONFIG_TNK
#define CFG_CLK_BUS                         HI3536_BUS_CLK
#define STMMAC_GMACADDR                     STMMAC_REG_BASE
#define STMMAC_DMAADDR                      (STMMAC_REG_BASE + 0x1000)
#define STMMAC_PHYADDR0                     1
#define STMMAC_PHYADDR1                     2
#define CONFIG_MAC0_PHY_GPIO_RESET
#define CONFIG_MAC0_PHY_RESET_GPIO_BASE     GPIO6_REG_BASE
#define CONFIG_MAC0_PHY_RESET_GPIO_BIT      5
#define CONFIG_MAC0_PHY_RESET_GPIO_DATA     1
#define CONFIG_MAC1_PHY_GPIO_RESET
#define CONFIG_MAC1_PHY_RESET_GPIO_BASE     GPIO6_REG_BASE
#define CONFIG_MAC1_PHY_RESET_GPIO_BIT      5
#define CONFIG_MAC1_PHY_RESET_GPIO_DATA     1
#endif

/*
 * Linux's share of DRAM: the SDK's (its kernel CONFIG_CMDLINE and
 * load3536 give the OS 128M); with 32M the MPP modules' load runs the
 * kernel out of memory.
 */
#define OPENIPC_OSMEM               "128M"

#include "openipc-hisilicon.h"

#endif /* __HI3536V100_H */

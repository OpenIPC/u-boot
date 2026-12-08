#ifndef __HI3535_H
#define __HI3535_H

#include <linux/sizes.h>
#include <asm/arch/platform.h>

#define CONFIG_HI3535

#define NAND_TEXT_ADRS              (NAND_MEM_BASE)
#define SF_TEXT_ADRS                (SFC_MEM_BASE)
#define MEM_BASE_DDR                (DDR_MEM_BASE)

#define CONFIG_SYS_CACHELINE_SIZE   32

/* the vendor first stage's steps after the register table */
#define CONFIG_DDR_TRAINING_V300
#define CONFIG_DDR_DATAEYE_TRAINING_STARTUP
#define CONFIG_SVB_ENABLE

/* Physical Memory Map */
#define CONFIG_SYS_TEXT_BASE        0x80800000
#define CONFIG_SYS_TEXT_BASE_ORI    0x80700000

#define CONFIG_NR_DRAM_BANKS        1
#define PHYS_SDRAM_1                0x80000000
/* the DDR window the vendor declares (CFG_DDR_SIZE); dram_init probes it */
#define PHYS_SDRAM_1_SIZE           0x40000000
#define CONFIG_SYS_SDRAM_BASE       PHYS_SDRAM_1

#define CONFIG_SYS_INIT_RAM_ADDR    PHYS_SDRAM_1
#define CONFIG_SYS_INIT_RAM_SIZE    0x100000
#define CONFIG_SYS_INIT_SP_ADDR     (CONFIG_SYS_TEXT_BASE - 0x100000)

#define CONFIG_SYS_LOAD_ADDR        0x82000000
#define CONFIG_SYS_GBL_DATA_SIZE    128
#define CONFIG_STACKSIZE            (128 * 1024)

#define CFG_BOOT_PARAMS             (PHYS_SDRAM_1 + 0x100)

/* AXI bus clock: 200 MHz or 250 MHz by CRG12 bit 0 (vendor hi3535.h) */
#define HW_REG(a) (*(volatile unsigned long *)(a))
#define A9_AXI_SCALE_REG            REG_CRG12_OFFSET
#define get_bus_clk() ({ \
	unsigned long busclk; \
	if (HW_REG(A9_AXI_SCALE_REG) & 0x1) \
		busclk = 200000000; \
	else \
		busclk = 250000000; \
	busclk; \
})

/* Timer: APB = AXI / 4, 256 prescaler */
#define CFG_TIMERBASE               TIMER0_REG_BASE
#define CFG_TIMER_CTRL              0xCA
#define CONFIG_SYS_TIMER_RATE       (get_bus_clk() / 4 / 256)
#define CONFIG_SYS_TIMER_COUNTER    (CFG_TIMERBASE + REG_TIMER_VALUE)
#define CONFIG_SYS_TIMER_COUNTS_DOWN

/* PL011 Serial Configuration: on the APB clock */
#define CONFIG_PL011_CLOCK          (get_bus_clk() / 4)
#define CONFIG_PL01x_PORTS          {(void *)UART0_REG_BASE}
#define CONFIG_CUR_UART_BASE        UART0_REG_BASE

/* SFC350 SPI Flash Controller, two chip selects */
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
#ifdef CONFIG_HISFC350_SPI_NOR
#define CONFIG_ENV_IS_IN_SPI_FLASH
#define CONFIG_ENV_SECT_SIZE        0x10000
#endif

#define CONFIG_SYS_FAULT_ECHO_LINK_DOWN

/*
 * GbE: the TOE's Synopsys GMACs at 0x12020000 (DMA at +0x1000; MAC 1 at
 * +0x4000), RGMII PHYs at 1 and 2 (the vendor hi3535.h, which has no
 * STMMAC_SINGLE_MAC)
 */
#ifdef CONFIG_NET_STMMAC_HI3536
#define CONFIG_TNK
#define CFG_CLK_BUS                 get_bus_clk()
#define STMMAC_GMACADDR             0x12020000
#define STMMAC_DMAADDR              (STMMAC_GMACADDR + 0x1000)
#define STMMAC_PHYADDR0             1
#define STMMAC_PHYADDR1             2
#endif

/* USB OHCI */
#ifdef CONFIG_USB_OHCI_NEW
#define CONFIG_SYS_USB_OHCI_REGS_BASE   0x10030000
#define CONFIG_SYS_USB_OHCI_SLOT_NAME   "hiusb-ohci"
#endif

#include "openipc-hisilicon.h"

#endif /* __HI3535_H */

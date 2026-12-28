/* SPDX-License-Identifier: GPL-2.0+ */
#ifndef FY01BOOT_H
#define FY01BOOT_H

typedef unsigned char u8;
typedef unsigned int u32;

#define readl(a)	(*(volatile u32 *)(a))
#define writel(v, a)	(*(volatile u32 *)(a) = (v))

static inline void setbits(u32 a, u32 bits) { writel(readl(a) | bits, a); }
static inline void clrbits(u32 a, u32 bits) { writel(readl(a) & ~bits, a); }

/* Clocks and resets */
#define AP_AHB_CLK		0x10000000
#define  AHB_CKG_SPIC		(1 << 15 | 1 << 8)	/* bus, serial clock */
#define AP_AHB_RST		0x10000044
#define  AHB_RST_SPIC		(1 << 10)
#define AP_APB_CLK		0x18000000
#define  APB_CKG_UART0		(1 << 10)
#define  APB_CKG_SYST		(1 << 0)
#define AP_APB_BUS_CLK		0x18000004
#define  APB_BUS_SPIC		(1 << 19)
#define  APB_BUS_UART0		(1 << 6)
#define  APB_BUS_SYST		(1 << 0)
#define CLK_SPIC_SEL		0x19f00230		/* 0 24, 1 64, 2 91.4 MHz */
#define CLK_UART0_SEL		0x19f00258		/* 0 24 MHz */

#define STRAP			0x28000074
#define  STRAP_NAND		(1 << 1)
#define ANA_BIAS		0x28500048
#define ANA_EPHY_CLK		0x28500090

#define SYSTIMER_MS		0x1a700004		/* counts milliseconds */
#define UART0			0x18300000

#define DDR_BASE		0x80000000
#define UBOOT_TEXT		0x81600000

/* U-Boot: what fits between it and the environment, on either flash */
#define NOR_UBOOT		0x8000
#define NOR_UBOOT_SIZE		(0x40000 - NOR_UBOOT)
#define NAND_UBOOT		0x20000
#define NAND_UBOOT_SIZE		0xa0000

u32 ms(void);
void put(const char *s);
void put_hex(u32 v);

/* The length of U-Boot, which fy01-image.py writes here */
extern const volatile u32 uboot_size;

void flash_init(void);
int nor_read(u32 from, u32 to, u32 len);
int nand_read(u32 from, u32 to, u32 len, u32 end);

#endif

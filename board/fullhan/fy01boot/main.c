// SPDX-License-Identifier: GPL-2.0+
/*
 * FY01's first stage (MC6630, MC6830): clocks, DDR, then U-Boot from the
 * flash the strap names.
 *
 * Written from the SPL in Molchip's MC6630 SDK V1.3.0 (U-Boot 2017.09,
 * board/molchip/fy01: spl.c, board.c, fy01_ddr.c). The DDR table and the
 * PHY's firmware are the SDK's (ddr.h, ddr.fw).
 */
#include "fy01boot.h"

extern const u32 ddr_fw[], ddr_fw_end[];

#define DDR_PHY_FW_PORT		0x2c200204
#define DDR_PHY_STATUS		0x2c200004
#define DDR_PHY_CA_WINDOW	0x2c20000c
#define DDR_PHY_RX_WINDOW	0x2c200010
#define DDR_PHY_TX_WINDOW	0x2c200014
#define DDR_PHY_RESULT		0x2c200508

/* The low bits of the address, which every register has clear, say what */
struct reg {
	u32 addr;
	u32 val;
	u32 mask;
};

#define OP_WAIT			1
#define OP_FW			2
#define SET(a, v, m)		{ a, v, m }
#define WAIT(a, v, m)		{ (a) | OP_WAIT, v, m }
#define FW()			{ OP_FW, 0, 0 }

static const struct reg ddr_table[] = {
#include "ddr.h"
};

u32 ms(void)
{
	return readl(SYSTIMER_MS);
}

static void delay_ms(u32 n)
{
	u32 t = ms();

	while (ms() - t <= n)
		;
}

static void uart_init(void)
{
	setbits(AP_APB_CLK, APB_CKG_UART0);
	setbits(AP_APB_BUS_CLK, APB_BUS_UART0);
	writel(0, CLK_UART0_SEL);
	writel(0, UART0 + 0x04);		/* no interrupts */
	writel(0x83, UART0 + 0x0c);
	writel(13, UART0 + 0x00);		/* 24 MHz / 16 / 115200 */
	writel(0, UART0 + 0x04);
	writel(0x03, UART0 + 0x0c);		/* 8N1 */
	writel(0x07, UART0 + 0x08);		/* FIFOs on, empty */
}

static void put_char(char c)
{
	u32 t = ms();

	while (!(readl(UART0 + 0x14) & 0x20) && ms() - t < 10)
		;
	writel(c, UART0);
}

void put(const char *s)
{
	for (; *s; s++) {
		if (*s == '\n')
			put_char('\r');
		put_char(*s);
	}
}

void put_hex(u32 v)
{
	int i;

	for (i = 28; i >= 0; i -= 4)
		put_char("0123456789abcdef"[v >> i & 0xf]);
}

static void stop(const char *why)
{
	put("fy01boot: ");
	put(why);
	put("\n");
	for (;;)
		;
}

/* Before the DDR, as the SDK's ana_bias_reset() */
static void analog_reset(void)
{
	setbits(ANA_BIAS, 1 << 16);
	delay_ms(100);
	clrbits(ANA_BIAS, 1 << 16);

	clrbits(ANA_EPHY_CLK, 1 << 11);
	delay_ms(100);
	setbits(ANA_EPHY_CLK, 1 << 11);
	delay_ms(10);
}

static void ddr_init(void)
{
	const struct reg *r, *end = ddr_table + sizeof(ddr_table) / sizeof(*r);
	const u32 *fw;
	u32 a, t;

	for (r = ddr_table; r < end; r++) {
		a = r->addr & ~3u;
		if (r->addr == OP_FW) {
			for (fw = ddr_fw; fw < ddr_fw_end; fw++)
				writel(*fw, DDR_PHY_FW_PORT);
		} else if (r->addr & OP_WAIT) {
			/*
			 * Calibration: keep off the bus while the PHY's own
			 * controller uses it (the SDK waits 500)
			 */
			if (a == DDR_PHY_STATUS)
				delay_ms(DDRFW_MS);
			for (t = ms(); (readl(a) & r->mask) != r->val;)
				if (ms() - t > 2000) {
					put("wait ");
					put_hex(a);
					put(" = ");
					put_hex(readl(a));
					put(", result ");
					put_hex(readl(DDR_PHY_RESULT));
					put("\n");
					stop("DDR set-up failed");
				}
		} else {
			writel((readl(a) & ~r->mask) | r->val, a);
		}
	}
}

static void ddr_report(void)
{
	put("DDR PHY ");
	put_hex(readl(DDR_PHY_STATUS));
	put(", windows: read ");
	put_hex(readl(DDR_PHY_RX_WINDOW));
	put(", write ");
	put_hex(readl(DDR_PHY_TX_WINDOW));
	put(", command ");
	put_hex(readl(DDR_PHY_CA_WINDOW));
	put("\n");
}

static void ddr_check(void)
{
	static const u32 pat[] = { 0x5a5aa5a5, 0xa5a55a5a };
	u32 i, n;

	for (n = 0; n < 2; n++) {
		for (i = 0; i < 0x400; i += 4)
			writel(pat[n] ^ i, DDR_BASE + i);
		for (i = 0; i < 0x400; i += 4)
			if (readl(DDR_BASE + i) != (pat[n] ^ i))
				stop("DDR does not hold what is written");
	}
}

void fy01boot(void)
{
	u32 first, len = uboot_size;

	setbits(AP_APB_CLK, APB_CKG_SYST);
	setbits(AP_APB_BUS_CLK, APB_BUS_SYST);
	uart_init();
	put("\nOpenIPC first stage, FY01\n");

	analog_reset();
	ddr_init();
	/* The table moves clocks the console may have been taking its own from */
	uart_init();
	ddr_report();
	ddr_check();

	flash_init();
	if (readl(STRAP) & STRAP_NAND) {
		if (!len || len > NAND_UBOOT_SIZE ||
		    nand_read(NAND_UBOOT, UBOOT_TEXT, len,
			      NAND_UBOOT + NAND_UBOOT_SIZE))
			stop("cannot read U-Boot from the NAND");
	} else if (!len || len > NOR_UBOOT_SIZE ||
		   nor_read(NOR_UBOOT, UBOOT_TEXT, len)) {
		stop("cannot read U-Boot from the NOR");
	}

	/* U-Boot starts with its vectors, a branch or a load to pc */
	first = readl(UBOOT_TEXT);
	if (first == 0 || first == 0xffffffff)
		stop("no U-Boot in the flash");

	asm volatile("mcr p15, 0, %0, c7, c5, 0\n\tdsb\n\tisb\n\tbx %1"
		     : : "r" (0), "r" (UBOOT_TEXT) : "memory");
	__builtin_unreachable();
}

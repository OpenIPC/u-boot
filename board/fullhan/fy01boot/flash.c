// SPDX-License-Identifier: GPL-2.0+
/*
 * FY01's flash controller, as much as loading U-Boot takes: whole commands
 * with their data in the 4 KiB buffer. After the SDK's drivers/spi/mc_spi.c
 * and board/molchip/fy01/molchip_{nor,nand}_spl.c.
 */
#include "fy01boot.h"
#include "../../../include/openipc-spinand.h"

#define SFC			0x1f000000
#define  CTRLR0			0x00	/* 0xC7: SPI mode 3, 8 bits */
#define  SSIENR			0x08
#define  SER			0x10
#define  BAUDR			0x14
#define  IMR			0x2c
#define  ISR			0x30
#define   DONE			0x20
#define  ICR			0x48
#define  RX_SAMPLE_DLY		0xf0
#define  CCFGR			0xf4
#define  TIMCR			0xfc
#define  CMD_MODE		0x100
#define   MODE_WRITE		(1 << 0)
#define   MODE_READ		(1 << 1)
#define   MODE_ECC		(1 << 2)
#define   MODE_DATA		(1 << 3)
#define   MODE_DATA_SPARE	(2 << 3)
#define  START			0x104
#define  CMD_SET0		0x108	/* 2:0 address, 13:8 spare - 1, 27:16 data - 1 */
#define  CMD_SET1		0x10c	/* opcode, address bytes 1 to 3 */
#define  CMD_SET2		0x110	/* 4, 5; 21:16 ECC position, 31:24 ECC bytes */
#define   ECC_8BIT		0x12120000	/* both 18, as the SDK has them */
#define  ECC_INFO		0x114	/* two bits per KiB: 2, not correctable */
#define  SPARE			0xf00
#define  DATA			0x1000

/* 0, or -1 when the controller does not finish: its buffer is an old one then */
static int run(u32 mode, u32 op, u32 addr, u32 naddr, u32 len, u32 spare)
{
	u32 set0 = naddr, t;

	if (len) {
		set0 |= (len - 1) << 16;
		mode |= spare ? MODE_DATA_SPARE : MODE_DATA;
	}
	if (spare)
		set0 |= (spare - 1) << 8;
	writel(mode, SFC + CMD_MODE);
	writel(set0, SFC + CMD_SET0);
	/* The first address byte out is the lowest of the register's */
	writel(op | addr << 8, SFC + CMD_SET1);
	writel(mode & MODE_ECC ? ECC_8BIT : 0, SFC + CMD_SET2);
	writel(1, SFC + START);
	for (t = ms(); !(readl(SFC + ISR) & DONE);)
		if (ms() - t >= 1000)
			return -1;
	(void)readl(SFC + ICR);
	return 0;
}

static void copy_out(u32 to, u32 len)
{
	u32 i;

	for (i = 0; i < len; i += 4)
		writel(readl(SFC + DATA + i), to + i);
}

static void nand_reset(void);

static void nor_wait(void)
{
	u32 t = ms();

	do {
		if (run(MODE_READ, 0x05, 0, 0, 1, 0))
			return;
	} while ((readl(SFC + DATA) & 1) && ms() - t < 1000);
}

void flash_init(void)
{
	u32 t;

	writel(2, CLK_SPIC_SEL);
	setbits(AP_APB_BUS_CLK, APB_BUS_SPIC);
	setbits(AP_AHB_CLK, AHB_CKG_SPIC);
	setbits(AP_AHB_RST, AHB_RST_SPIC);
	for (t = ms(); ms() - t < 2;)
		;
	clrbits(AP_AHB_RST, AHB_RST_SPIC);

	writel(0, SFC + SSIENR);
	writel(0xc7, SFC + CTRLR0);
	writel(2, SFC + BAUDR);			/* 45.7 MHz */
	writel(DONE, SFC + IMR);
	writel(0, SFC + RX_SAMPLE_DLY);
	writel(0, SFC + TIMCR);
	writel(0, SFC + CCFGR);
	writel(1, SFC + SER);
	writel(1, SFC + SSIENR);

	/* Out of whatever a reset caught the chip in */
	if (readl(STRAP) & STRAP_NAND) {
		nand_reset();
	} else {
		nor_wait();
		run(MODE_WRITE, 0x66, 0, 0, 0, 0);
		run(MODE_WRITE, 0x99, 0, 0, 0, 0);
		for (t = ms(); ms() - t < 2;)
			;
		nor_wait();
	}
}

int nor_read(u32 from, u32 to, u32 len)
{
	u32 n;

	for (; len; len -= n, from += n, to += n) {
		n = len < 4096 ? len : 4096;
		if (run(MODE_READ, 0x03, (from >> 16 & 0xff) | (from & 0xff00) |
			(from & 0xff) << 16, 3, n, 0))
			return -1;
		copy_out(to, n);
	}
	return 0;
}

#define NAND_PAGE		2048
#define NAND_BLOCK		(64 * NAND_PAGE)
#define NAND_SPARE		32	/* per KiB, of which the ECC is the end */

static int nand_two_planes;

int memcmp(const void *a, const void *b, size_t n)
{
	const u8 *p = a, *q = b;

	for (; n; n--, p++, q++)
		if (*p != *q)
			return *p - *q;
	return 0;
}

void *memset(void *to, int c, size_t n)
{
	u8 *p = to;

	while (n--)
		*p++ = c;
	return to;
}

static u32 nand_get(u32 reg)
{
	if (run(MODE_READ, 0x0f, reg, 1, 1, 0))
		return 0xff;
	return readl(SFC + DATA) & 0xff;
}

/* A register that cannot be read is all ones, so not ready */
static int nand_wait(void)
{
	u32 t = ms();

	while (nand_get(0xc0) & 1)
		if (ms() - t >= 100)
			return -1;
	return 0;
}

static void nand_set(u32 reg, u32 val)
{
	writel(val, SFC + DATA);
	run(MODE_WRITE, 0x1f, reg, 1, 1, 0);
}

/* A part in no table: its ONFI parameter page, page 1 of the OTP area */
static int nand_onfi(struct openipc_spinand *part)
{
	static u32 buf[3 * 256 / 4];
	u32 cfg = nand_get(0xb0);
	int ret;

	nand_set(0xb0, (cfg | 0x40) & ~0x10u);
	ret = run(MODE_WRITE, 0x13, 1 << 16, 3, 0, 0) || nand_wait() ||
	      run(MODE_READ, 0x03, 0, 3, sizeof(buf), 0);
	if (!ret)
		copy_out((u32)buf, sizeof(buf));
	nand_set(0xb0, cfg);
	return ret ? -1 : openipc_spinand_onfi((u8 *)buf, sizeof(buf), part);
}

static void nand_reset(void)
{
	const struct openipc_spinand *part;
	struct openipc_spinand onfi;
	u32 t = ms(), id[2];

	run(MODE_WRITE, 0xff, 0, 0, 0, 0);
	while (ms() - t < 3)
		;
	nand_wait();

	/* The controller's ECC is what the ROM reads with: the chip's off */
	nand_set(0xb0, nand_get(0xb0) & ~0x10u);

	/* A dummy byte first; some chips send their ID in its place too */
	run(MODE_READ, 0x9f, 0, 1, 8, 0);
	copy_out((u32)id, sizeof(id));
	put("NAND ");
	put_hex(id[0]);
	put("\n");

	/* With two planes, bit 12 of the column picks one */
	part = openipc_spinand_find((u8 *)id, 5, 0);
	if (!part && !nand_onfi(&onfi))
		part = &onfi;
	nand_two_planes = part && part->planes > 1;
}

static int blank(u32 kib)
{
	u32 i, bad = 0;

	for (i = 0; i < 1024; i += 4)
		bad |= ~readl(SFC + DATA + kib * 1024 + i);
	return !bad;
}

/* -1: not correctable, -2: the controller or the chip does not answer */
static int nand_page(u32 at)
{
	u32 page = at / NAND_PAGE, column = 0, ecc;

	if (run(MODE_WRITE, 0x13, (page >> 16 & 0xff) | (page & 0xff00) |
		(page & 0xff) << 16, 3, 0, 0) || nand_wait())
		return -2;
	if (nand_two_planes && (at / NAND_BLOCK & 1))
		column = 0x10;
	if (run(MODE_READ | MODE_ECC, 0x03, column, 3, NAND_PAGE, NAND_SPARE))
		return -2;
	ecc = readl(SFC + ECC_INFO);
	if ((ecc & 3) == 2 && !blank(0))
		return -1;
	if ((ecc >> 2 & 3) == 2 && !blank(1))
		return -1;
	return 0;
}

/*
 * From..end holds len bytes, bad blocks skipped as nand write skips them. With
 * too many of those the end comes before the last byte: an error.
 */
int nand_read(u32 from, u32 to, u32 len, u32 end)
{
	int good = 1;
	u32 n;

	for (; len && from < end; from += NAND_PAGE) {
		if (!(from % NAND_BLOCK)) {
			if (nand_page(from) == -2)
				return -1;
			good = (readl(SFC + SPARE) & 0xff) == 0xff;
		}
		if (!good)
			continue;
		if (nand_page(from)) {
			put("cannot read ");
			put_hex(from);
			put("\n");
			return -1;
		}
		n = len < NAND_PAGE ? len : NAND_PAGE;
		copy_out(to, n);
		to += n;
		len -= n;
	}
	if (len)
		put("too many bad blocks\n");
	return len ? -1 : 0;
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include <stddef.h>
#include <stdint.h>

#if defined(FH8652) || defined(FH8656) || defined(FH8658)
#define FH865X
#elif defined(FH8852V100) || defined(FH8856V100)
#define FH885XV100
#endif

#define DDR_BASE	0xA0000000u

#define PMU		0xF0000000u
#define PMU_PACKAGE_ID	(PMU + 0x004)
#define PMU_SYS_CTRL	(PMU + 0x00C)
#define PMU_PLL0	(PMU + 0x010)
#define PMU_PLL1	(PMU + 0x014)
#define PMU_PLL_CFG	(PMU + 0x018)
#define PMU_CLK_GATE	(PMU + 0x01C)
#define PMU_CLK_DIV0	(PMU + 0x024)
#define PMU_CLK_DIV3	(PMU + 0x030)
#define PMU_CLK_DIV4	(PMU + 0x034)
#define PMU_SWRST	(PMU + 0x040)
#define PMU_5C		(PMU + 0x05C)
#define PMU_74		(PMU + 0x074)
#define PMU_PAD(n)	(PMU + 0x080 + 4 * (n))
#define PMU_PLL_LOCK	(PMU + 0x204)
#define PMU_PTS		(PMU + 0x22C)
#define PMU_234		(PMU + 0x234)
#define PMU_SLOT_WE	(PMU + 0x32C)
#define PMU_DDR_SIZE	(PMU + 0x334)
#define PMU_CHIP_INFO	(PMU + 0x33C)
#define PMU_EPHY_TRIM	(PMU + 0x340)
#define PMU_TSENSOR	(PMU + 0x344)
#define PMU_TSENSOR2	(PMU + 0x348)
#define PMU_EFUSE_364	(PMU + 0x364)
#define PACKAGE_MASK	0xFFFFu
#define GATE_DDR	(1u << 6)
#define GATE_SPI0	(1u << 7)
#define GATE_SPI1	(1u << 8)
#define GATE_UART0	(1u << 13)
#define GATE_UART1	(1u << 14)
#define SWRST_DDR	(3u << 2)

#ifdef FH885XV100
#define GPIO		0xF4000000u
#define FLASH_CS	(1u << 22)
#else
#define GPIO		0xF0300000u
#define FLASH_CS	(1u << 6)
#endif
#define GPIO_DR		(GPIO + 0x00)
#define GPIO_DDR	(GPIO + 0x04)

#define SSI		0xF0500000u
#define SSI_CTRLR0	(SSI + 0x00)
#define SSI_ENR		(SSI + 0x08)
#define SSI_SER		(SSI + 0x10)
#define SSI_BAUDR	(SSI + 0x14)
#define SSI_RXFLR	(SSI + 0x24)
#define SSI_IMR		(SSI + 0x2C)
#define SSI_DMACR	(SSI + 0x4C)
#define SSI_DR		(SSI + 0x60)
#define SSI_RX_DELAY	(SSI + 0xF0)
#define SSI_CCFGR	(SSI + 0xF4)
#define SSI_OPCR	(SSI + 0xF8)
#define SSI_FIFO	32u

#define UART		0xF0700000u
#define UART_THR	(UART + 0x00)
#define UART_DLL	(UART + 0x00)
#define UART_DLH	(UART + 0x04)
#define UART_FCR	(UART + 0x08)
#define UART_LCR	(UART + 0x0C)
#define UART_LSR	(UART + 0x14)
#define UART_USR	(UART + 0x7C)

#define EFUSE		0xF1600000u
#define EFUSE_CMD	(EFUSE + 0x00)
#define EFUSE_KEY	(EFUSE + 0x08)
#define EFUSE_DOUT	(EFUSE + 0x28)
#define EFUSE_STATUS	(EFUSE + 0x2C)

#define MIPI_DPHY_D4	0xF17000D4u

#define DDRC		0xED000000u
#define DDRC_LATCH	(DDRC + 0x060)
#define DDRC_BIST_GO	(DDRC + 0x0AC)
#define DDRC_BIST	(DDRC + 0x0B0)
#define DDRC_BIST_ADDR	(DDRC + 0x0B4)
#define DDRC_BIST_MASK	(DDRC + 0x0E4)
#define DDRC_INT	(DDRC + 0x0EC)
#define DDRC_INT_CLEAR	(DDRC + 0x0F0)
#define DDRC_DQS(n)	(DDRC + 0x214 + 0x80 * (n))
#define BIST_GO		(1u << 24)
#define BIST_FULL	(1u << 24)
#define BIST_READ	(1u << 16)
#define BIST_FULL_OK	(1u << 1)
#define BIST_READ_OK	(1u << 0)
#define BIST_DONE	(1u << 6)

#define SPINS		1000000u
#define HDR_RECORDS	0x100u
#define HDR_LIMIT	0x1000u
#define TYPE_UBOOT	0x11u
#define TYPE_BACKUP	0x91u

struct record {
	char name[16];
	uint32_t pid, comp, raw_size, w1c;
	uint32_t size, offset, load, entry;
	uint32_t type, crc, log2_size, w3c;
};

struct op {
	uint32_t addr, value, arg, op;
};

void enter(uint32_t entry) __attribute__((noreturn));
void spl_main(void) __attribute__((noreturn));

static inline uint32_t rd(uint32_t a)
{
	return *(volatile uint32_t *)a;
}

static inline void wr(uint32_t a, uint32_t v)
{
	*(volatile uint32_t *)a = v;
}

static void update(uint32_t a, uint32_t clear, uint32_t set)
{
	wr(a, (rd(a) & ~clear) | set);
}

static int wait(uint32_t a, uint32_t mask, uint32_t want)
{
	uint32_t n;

	for (n = 0; n < SPINS; n++)
		if ((rd(a) & mask) == want)
			return 0;
	return -1;
}

#ifdef FH885XV100
#define UART_DIV4_MASK	0x1F
#define SPI_DIV3	0
#define SPI_CCFGR	(1u << 13)
#elif defined(FH865X)
#define UART_DIV4_MASK	0x1F
#define SPI_DIV3	11
#define SPI_CCFGR	(1u << 13 | 1u << 15)
#else
#define UART_DIV4_MASK	0x3F
#define SPI_DIV3	9
#define SPI_CCFGR	(1u << 13 | 1u << 15)
#endif

#if defined(FH865X) || defined(FH885XV100)
static uint32_t pts(void)
{
	wr(PMU_PTS, 1);
	return rd(PMU_PTS);
}

static void udelay(uint32_t us)
{
	uint32_t start = pts();

	while (pts() - start <= us)
		;
}
#endif

static void uart_init(void)
{
#ifdef FH865X
	wr(PMU_PAD(3), 0x10001100);
	wr(PMU_PAD(4), 0x10001100);
#elif defined(FH885XV100)
	wr(PMU_PAD(50), 0x00101130);
	wr(PMU_PAD(51), 0x00101130);
#endif
	update(PMU_CLK_DIV4, UART_DIV4_MASK, 5);
	update(PMU_CLK_GATE, GATE_UART0, 0);
	wait(UART_USR, 1, 0);
	wr(UART_LCR, 0x83);
	wr(UART_DLL, 9);
	wr(UART_DLH, 0);
	wr(UART_LCR, 0x03);
	wr(UART_FCR, 0x07);
}

static void print(const char *s)
{
	for (; *s; s++) {
		wait(UART_LSR, 0x20, 0x20);
		wr(UART_THR, *s);
	}
}

static void print_hex(uint32_t v)
{
	char s[9];
	int i;

	for (i = 0; i < 8; i++)
		s[i] = "0123456789abcdef"[v >> (28 - 4 * i) & 15];
	s[8] = 0;
	print(s);
}

static void halt(const char *why) __attribute__((noreturn));
static void halt(const char *why)
{
	print(why);
	print(" [HALT]\r\n");
	for (;;)
		;
}

#ifndef FH885XV100
static int efuse(uint32_t index)
{
	int v = -1;

	wr(EFUSE_KEY, 0x92FC0025);
	wr(EFUSE_CMD, 1);
	if (!wait(EFUSE_STATUS, 1u << 1, 1u << 1)) {
		wr(EFUSE_CMD, index << 4 | 3);
		if (!wait(EFUSE_STATUS, 1u << 3, 1u << 3))
			v = rd(EFUSE_DOUT) & 0xFF;
	}
	wr(EFUSE_KEY, 0);
	return v;
}

static void slot(uint32_t bit, uint32_t reg, uint32_t v)
{
	wr(PMU_SLOT_WE, 1u << bit);
	wr(reg, v);
	wr(PMU_SLOT_WE, 0);
}
#endif

#ifdef FH865X
static void handoff_words(void)
{
	int b0 = efuse(60), b1 = efuse(61), b2 = efuse(62);
	uint32_t ts = 0;

	if (b0 < 0 || b1 < 0 || b2 < 0)
		print("eFuse: no answer\r\n");
	if (b0 >= 0 && b1 >= 0)
		ts = b0 | b1 << 8;
	if (b2 < 0)
		b2 = 0;
	slot(4, PMU_EPHY_TRIM, b2 & 0x1F);
	slot(5, PMU_TSENSOR, ts);
	slot(6, PMU_TSENSOR2, ts);
	slot(13, PMU_EFUSE_364, b2 >> 5);
}
#elif !defined(FH885XV100)
static uint32_t handoff_words(void)
{
#ifndef FH8626V200
	uint32_t package = rd(PMU_PACKAGE_ID) & 0xF;
#endif
	int ts = efuse(60), lo = efuse(61), hi = efuse(62);
	uint32_t trim = 0;

	if (ts < 0 || lo < 0 || hi < 0)
		print("eFuse: no answer\r\n");
	if (lo >= 0 && hi >= 0)
		trim = lo | hi << 8;
	slot(4, PMU_EPHY_TRIM, trim);
	slot(5, PMU_TSENSOR, ts < 0 ? 0 : ts << 4);
#ifdef FH8626V200
	slot(3, PMU_CHIP_INFO, 0x20003);
	slot(13, PMU_EFUSE_364, ~4u);
	update(PMU_5C, 0x50, 0);
	update(MIPI_DPHY_D4, 1u << 26, 0);
	slot(1, PMU_DDR_SIZE, 0x200);
	return 64 << 20;
#else
	slot(3, PMU_CHIP_INFO, package <= 1 ? 0x200003 :
	     package == 3 && !trim ? 0x10003 : 3);
	slot(1, PMU_DDR_SIZE, package <= 1 ? 0x400 : 0x200);
	return package <= 1 ? 128 << 20 : 64 << 20;
#endif
}
#endif

static void memtest(uint32_t size)
{
	uint32_t a, bad = 0;

	for (a = 4; a < size; a <<= 1)
		wr(DDR_BASE + a, ~a);
	for (a = 0x100000; a < 0x120000; a += 4)
		wr(DDR_BASE + a, a * 0x9E3779B1u);
	for (a = 0x100000; a < 0x120000; a += 4)
		bad |= rd(DDR_BASE + a) ^ a * 0x9E3779B1u;
	for (a = 4; a < size; a <<= 1)
		if (a != 0x100000)
			bad |= rd(DDR_BASE + a) ^ ~a;
	print("DRAM:  ");
	print(size >> 29 ? "512" : size >> 28 ? "256" :
	      size >> 27 ? "128" : "64");
	print(" MiB, test ");
	if (bad) {
		print("failed, bits ");
		print_hex(bad);
		halt("");
	}
	print("OK\r\n");
}

static void flash_select(int on)
{
	if (on) {
		update(GPIO_DR, FLASH_CS, 0);
		wr(SSI_SER, 1);
	} else {
		wr(SSI_SER, 0);
		update(GPIO_DR, 0, FLASH_CS);
	}
}

static void flash_init(uint32_t divider)
{
	update(PMU_234, 1, 0);
	update(PMU_CLK_DIV3, 0xFF, SPI_DIV3);
	update(PMU_CLK_GATE, GATE_SPI0, 0);
	update(GPIO_DR, 0, FLASH_CS);
	update(GPIO_DDR, 0, FLASH_CS);
	wr(SSI_ENR, 0);
	wr(SSI_CTRLR0, 0xC7);
	wr(SSI_BAUDR, divider);
	wr(SSI_IMR, 0);
	wr(SSI_DMACR, 0);
	wr(SSI_SER, 0);
	wr(SSI_RX_DELAY, 1);
	update(SSI_CCFGR, 0x1FFFF, SPI_CCFGR);
	update(SSI_OPCR, 0x30000, 0xFF << 20);
	wr(SSI_ENR, 1);
}

static int flash_xfer(const uint8_t *tx, uint8_t *rx, uint32_t len)
{
	uint32_t n, i, spins;
	uint8_t b;

	while (len) {
		n = len < SSI_FIFO ? len : SSI_FIFO;
		for (i = 0; i < n; i++)
			wr(SSI_DR, tx ? tx[i] : 0xFF);
		for (i = 0; i < n; i++) {
			for (spins = 0; !rd(SSI_RXFLR); spins++)
				if (spins == SPINS)
					return -1;
			b = rd(SSI_DR);
			if (rx)
				*rx++ = b;
		}
		if (tx)
			tx += n;
		len -= n;
	}
	return 0;
}

static int flash_read(uint32_t from, void *to, uint32_t len)
{
	uint8_t cmd[4] = { 0x03, from >> 16, from >> 8, from };
	int ret;

	flash_select(1);
	ret = flash_xfer(cmd, NULL, sizeof(cmd)) || flash_xfer(NULL, to, len);
	flash_select(0);
	return ret;
}

static uint32_t crc32(const uint8_t *p, uint32_t len)
{
	uint32_t table[16], c, i, k;

	for (i = 0; i < 16; i++) {
		for (c = i, k = 0; k < 4; k++)
			c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0);
		table[i] = c;
	}
	for (c = ~0u; len--; p++) {
		c ^= *p;
		c = c >> 4 ^ table[c & 15];
		c = c >> 4 ^ table[c & 15];
	}
	return c;
}

static const char *find(uint32_t mask, uint32_t type, uint32_t pid,
			struct record *r)
{
	uint32_t head[6], end, at;

	if (flash_read(0, head, sizeof(head)))
		return "flash: no answer";
	if (head[0] != 0x2A4C4232 || head[1] != 0x4442414F)
		return "flash: no boot header";
	end = head[5] < HDR_LIMIT ? head[5] : HDR_LIMIT;
	for (at = HDR_RECORDS; at + sizeof(*r) <= end; at += sizeof(*r)) {
		if (flash_read(at, r, sizeof(*r)))
			return "flash: no answer";
		if ((r->type & mask) == type &&
		    (!pid || (r->pid & PACKAGE_MASK) == pid))
			return NULL;
	}
	return type == TYPE_UBOOT ? "flash: no U-Boot" : "flash: no record";
}

static const char *load(uint32_t type, uint32_t ddr_size, uint32_t *entry)
{
	struct record r;
	const char *why = find(~0u, type, 0, &r);

	if (why)
		return why;
	if (r.comp || !r.size || r.load < DDR_BASE ||
	    r.load - DDR_BASE >= ddr_size ||
	    r.size > ddr_size - (r.load - DDR_BASE))
		return "U-Boot: bad record";
	if (flash_read(r.offset, (void *)r.load, r.size))
		return "flash: no answer";
	if (crc32((const uint8_t *)r.load, r.size) != r.crc)
		return "U-Boot: bad CRC";
	*entry = r.entry;
	return NULL;
}

static const uint8_t dividers[] = { 4, 4, 16 };

#if defined(FH865X) || defined(FH885XV100)
static struct op script[0x1100 / sizeof(struct op)];

static int script_load(uint32_t mask, uint32_t type, struct record *r)
{
	const char *why = NULL;
	uint32_t i;

	for (i = 0; i < sizeof(dividers); i++) {
		flash_init(dividers[i]);
		why = find(mask, type, rd(PMU_PACKAGE_ID) & PACKAGE_MASK, r);
		if (!why && (!r->size || r->size > sizeof(script)))
			why = "bad record";
		if (!why && flash_read(r->offset, script, r->size))
			why = "flash: no answer";
		if (!why && crc32((const uint8_t *)script, r->size) != r->crc)
			why = "bad CRC";
		if (!why)
			return 0;
	}
	print("DDR script: ");
	print(why);
	print("\r\n");
	return -1;
}

static void script_run(uint32_t size)
{
	const struct op *p, *end = script + size / sizeof(*p);
	volatile uint32_t n;

	for (p = script; p < end; p++) {
		switch (p->op) {
		case 1:
			for (n = p->arg; n && rd(p->addr) != p->value; n--)
				;
			continue;
		case 2:
			for (n = p->arg; n && !(rd(p->addr) & p->value); n--)
				;
			continue;
		case 3:
			wr(p->addr, p->value);
			break;
		case 4:
			update(p->addr, 0, p->value);
			break;
		case 5:
			update(p->addr, p->value, 0);
			break;
		default:
			continue;
		}
		for (n = 0; n < p->arg; n++)
			;
	}
}

static int bist(uint32_t mode, uint32_t log2_size, uint32_t ok)
{
	uint32_t start;

	update(DDRC_BIST_GO, BIST_GO, 0);
	update(DDRC_INT_CLEAR, 0, BIST_DONE);
	if (mode == BIST_FULL)
		update(DDRC_BIST_MASK, 0, 1u << 16);
	update(DDRC_BIST, 0x1F00, log2_size << 8);
	wr(DDRC_BIST_ADDR, 0);
	update(DDRC_BIST, BIST_FULL | BIST_READ, mode);
	update(DDRC_BIST_GO, 0, BIST_GO);
	start = pts();
	while (!(rd(DDRC_INT) & BIST_DONE) && pts() - start <= 100000000)
		;
	update(DDRC_BIST_GO, BIST_GO, 0);
	return (rd(DDRC_BIST) & ok) != 0;
}

static void dqs_latch(void)
{
	uint32_t v = (rd(DDRC_LATCH) & 0x1000101) + 0x100;
	int i;

	for (i = 0; i < 3; i++)
		wr(DDRC_LATCH, v);
}

static void dqs_centre(int lane, uint32_t keep, uint32_t shift)
{
	uint32_t i, first = 0, last = 0, run = 0;

	for (i = 0; i < 0x100; i++) {
		wr(DDRC_DQS(lane), keep | i << shift);
		if (shift)
			dqs_latch();
		if (bist(BIST_READ, 8, BIST_READ_OK)) {
			if (!run++)
				first = i;
			last = i;
		} else if (run > 10) {
			break;
		} else {
			run = 0;
		}
	}
	if (run <= 10) {
		print("DDR: no read window\r\n");
		first = 0x40;
		last = 0x40;
	}
	wr(DDRC_DQS(lane), keep | (first + last) / 2 << shift);
	dqs_latch();
}

static void ddr_train(uint32_t log2_size)
{
	int lane;

	if (!bist(BIST_FULL, log2_size, BIST_FULL_OK)) {
		print("DDR: self-test failed\r\n");
		return;
	}
	for (lane = 0; lane < 2; lane++) {
		wr(DDRC_DQS(lane), 0x4000);
		dqs_latch();
		dqs_centre(lane, 0x4000, 0);
	}
	for (lane = 0; lane < 2; lane++)
		dqs_centre(lane, rd(DDRC_DQS(lane)) & 0xFF, 8);
}
#endif

#ifdef FH865X
static void dqs_earlier(uint32_t by)
{
	uint32_t v;
	int lane;

	for (lane = 0; lane < 2; lane++) {
		v = rd(DDRC_DQS(lane));
		wr(DDRC_DQS(lane), v - ((v & 0xFF) < by ? v & 0xFF : by));
	}
}

static uint32_t ddr3_init(void)
{
	static const uint16_t types[] = { 0, 0x1150, 0x1250, 0x1450 };
	uint32_t n;
	struct record r;

	for (n = 29; n > 25; n--)
		if (bist(BIST_FULL, n, BIST_FULL_OK))
			break;
	if (n == 25)
		n = 29;
	slot(1, PMU_DDR_SIZE, 1u << (n - 17));
	if (n == 26 || script_load(0xFFF0, types[n - 26], &r)) {
		print("DDR: left as the boot ROM set it\r\n");
		return 1u << n;
	}
	wr(DDRC_INT_CLEAR, 0xFFFFFF);
	wr(PMU_SWRST, ~SWRST_DDR);
	wait(PMU_SWRST, ~0u, ~0u);
	udelay(1000);
	script_run(r.size);
	if ((r.type & 3) == 3)
		ddr_train(r.log2_size);
	dqs_earlier(14);
	udelay(1000);
	return 1u << n;
}

static uint32_t ddr_init(void)
{
	handoff_words();
	switch (rd(PMU_PACKAGE_ID) & PACKAGE_MASK) {
	case 0x850F:
	case 0x850E:
		slot(1, PMU_DDR_SIZE, 0x200);
		return 64 << 20;
	case 0x850B:
		slot(1, PMU_DDR_SIZE, 0x400);
		dqs_earlier(6);
		return 128 << 20;
	case 0x8507:
		return ddr3_init();
	}
	print("Unknown package, DDR size not set\r\n");
	return 64 << 20;
}

static void board_init(void)
{
	int pad;

	update(PMU_234, 1, 0);
	for (pad = 54; pad <= 58; pad++)
		wr(PMU_PAD(pad), 0x01011030);
	update(GPIO_DR, 0x1F << 19, 0);
	update(GPIO_DDR, 0, 0x1F << 19);
}
#elif defined(FH885XV100)
static void spin(uint32_t loops)
{
	volatile uint32_t n;

	for (n = 0; n < loops; n++)
		;
}

static void pll_init(uint32_t pll, uint32_t v, uint32_t mask, uint32_t cfg,
		     uint32_t lock)
{
	int i;

	for (i = 0; i < 3; i++) {
		wr(pll, v | 1u << 30);
		update(PMU_PLL_CFG, mask, cfg);
		spin(3000);
		if (pll == PMU_PLL1)
			udelay(1000);
		wr(pll, v);
		spin(6000);
		if (pll == PMU_PLL1)
			udelay(2000);
		if (rd(PMU_PLL_LOCK) & lock)
			break;
	}
}

static void board_init(void)
{
	int pad;

	update(PMU_CLK_GATE, 0, GATE_SPI1 | GATE_UART1);
	update(PMU_234, 1, 0);
	wr(PMU_PAD(18), 0x00101130);
	for (pad = 35; pad <= 38; pad++)
		wr(PMU_PAD(pad), 0x01101130);
	wr(PMU_SYS_CTRL, 0x70);
	pll_init(PMU_PLL0, 0x01000064, 0x00FFFFFF, 0x00198819, 1u << 5);
	update(PMU_CLK_DIV0, 0xF, 0);
	wr(PMU_SYS_CTRL, 0x71);
	update(PMU_CLK_GATE, 0, GATE_DDR);
	pll_init(PMU_PLL1, 0x00010042, 0xFFFF00FF, 0x88190019, 1u << 6);
	update(PMU_CLK_GATE, GATE_DDR, 0);
	update(PMU_74, 0, 1);
}

static uint32_t ddr_init(void)
{
	struct record r;

	if (script_load(0xF0, 0x40, &r))
		halt("DDR: nothing to set it up with");
	script_run(r.size);
	if ((r.type & 3) == 3)
		ddr_train(r.log2_size);
	return 1u << r.log2_size;
}
#else
static void board_init(void)
{
}

static uint32_t ddr_init(void)
{
	return handoff_words();
}
#endif

void spl_main(void)
{
	static const uint8_t types[] = {
		TYPE_UBOOT,
#ifdef FH865X
		TYPE_BACKUP,
#endif
	};
	const char *why = NULL;
	uint32_t size, entry, i, t;

	board_init();
	uart_init();
	print("\r\nOpenIPC SPL " SPL_VERSION "\r\nSoC:   " SPL_SOC ", package ");
	print_hex(rd(PMU_PACKAGE_ID));
	print("\r\n");
	size = ddr_init();
	memtest(size);
	for (t = 0; t < sizeof(types); t++) {
		for (i = 0; i < sizeof(dividers); i++) {
			flash_init(dividers[i]);
			why = load(types[t], size, &entry);
			if (!why) {
				print("Jumping to U-Boot\r\n");
				wait(UART_LSR, 0x40, 0x40);
				enter(entry);
			}
			print(why);
			print("\r\n");
		}
	}
	halt("Nothing to start");
}

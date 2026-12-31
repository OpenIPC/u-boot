// SPDX-License-Identifier: GPL-2.0-or-later
#include <stddef.h>
#include <stdint.h>

#define DDR_BASE	0xA0000000u

#define PMU		0xF0000000u
#define PMU_PACKAGE_ID	(PMU + 0x004)
#define PMU_CLK_GATE	(PMU + 0x01C)
#define PMU_CLK_DIV3	(PMU + 0x030)
#define PMU_CLK_DIV4	(PMU + 0x034)
#define PMU_5C		(PMU + 0x05C)
#define PMU_234		(PMU + 0x234)
#define PMU_SLOT_WE	(PMU + 0x32C)
#define PMU_DDR_SIZE	(PMU + 0x334)
#define PMU_CHIP_INFO	(PMU + 0x33C)
#define PMU_EPHY_TRIM	(PMU + 0x340)
#define PMU_TSENSOR	(PMU + 0x344)
#define PMU_EFUSE_364	(PMU + 0x364)
#define GATE_SPI0	(1u << 7)
#define GATE_UART0	(1u << 13)

#define GPIO0		0xF0300000u
#define GPIO_DR		(GPIO0 + 0x00)
#define GPIO_DDR	(GPIO0 + 0x04)
#define FLASH_CS	(1u << 6)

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

#define SPINS		1000000u
#define HDR_RECORDS	0x100u
#define HDR_LIMIT	0x1000u
#define TYPE_UBOOT	0x11u

struct record {
	char name[16];
	uint32_t pid, comp, raw_size, w1c;
	uint32_t size, offset, load, entry;
	uint32_t type, crc, w38, w3c;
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

static void uart_init(void)
{
	update(PMU_CLK_DIV4, 0x3F, 5);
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
	print(size >> 27 ? "128 MiB, test " : "64 MiB, test ");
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
	update(PMU_CLK_DIV3, 0xFF, 9);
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
	update(SSI_CCFGR, 0x1FFFF, 1u << 13 | 1u << 15);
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

static const char *load(uint32_t ddr_size, uint32_t *entry)
{
	uint32_t head[6], end, at;
	struct record r;

	if (flash_read(0, head, sizeof(head)))
		return "flash: no answer";
	if (head[0] != 0x2A4C4232 || head[1] != 0x4442414F)
		return "flash: no boot header";
	end = head[5] < HDR_LIMIT ? head[5] : HDR_LIMIT;
	for (at = HDR_RECORDS; at + sizeof(r) <= end; at += sizeof(r)) {
		if (flash_read(at, &r, sizeof(r)))
			return "flash: no answer";
		if (r.type != TYPE_UBOOT)
			continue;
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
	return "flash: no U-Boot";
}

void spl_main(void)
{
	static const uint8_t dividers[] = { 4, 4, 16 };
	const char *why = NULL;
	uint32_t size, entry, i;

	uart_init();
	print("\r\nOpenIPC SPL " SPL_VERSION "\r\nSoC:   " SPL_SOC ", package ");
	print_hex(rd(PMU_PACKAGE_ID));
	print("\r\n");
	size = handoff_words();
	memtest(size);
	for (i = 0; i < sizeof(dividers); i++) {
		flash_init(dividers[i]);
		why = load(size, &entry);
		if (!why) {
			print("Jumping to U-Boot\r\n");
			wait(UART_LSR, 0x40, 0x40);
			enter(entry);
		}
		print(why);
		print("\r\n");
	}
	halt("Nothing to start");
}

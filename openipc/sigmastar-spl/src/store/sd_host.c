/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "sd_host.h"

#define EVENT		0x00
#define EVENT_IRQ	0x01
#define MMA_PRI		0x02
#define DMA_ADDR	0x03
#define DMA_LEN		0x05
#define FUNC_CTL	0x07
#define BLK_CNT		0x08
#define BLK_SIZE	0x09
#define CMD_RSP_SIZE	0x0A
#define SD_MODE		0x0B
#define SD_CTL		0x0C
#define SD_STS		0x0D
#define DDR_MOD		0x0F
#define SDIO_MODE	0x12
#define JOB_MODE	0x19
#define FIFO		0x20
#define BOOT		0x37
#define FCIE_RST	0x3F
#define JOB_PATH	0x63

#define EV_DATA		0x01
#define EV_CMD		0x02
#define EV_ERROR	0x04
#define EV_ALL		0x37
#define FUNC_SD		0x04
#define CMD_BYTES	0x500
#define MODE_CLK	0x01
#define MODE_4BIT	0x02
#define MODE_8BIT	0x04
#define MODE_STOP_CLK	0x80
#define CTL_CMD		0x04
#define CTL_DATA	0x08
#define CTL_START	0x40
#define STS_NO_CRC	0x10
#define STS_ERRORS	0x3F
#define STS_DAT0	0x100
#define RST_RELEASE	0x01

#define CMD_MS		10
#define DATA_MS		2010
#define BUSY_MS		1000
#define RESET_MS	100
#define GAP_US		27
#define CLEAR_TRIES	4

static struct {
	uint32_t base;
	uint16_t timing, width, mode, ctl;
	uint8_t gen, func, mmc, busy;
} host;

void sd_steps(const struct sd_step *s)
{
	for (; s->reg; s++) {
		if (s->reg == SD_MS)
			delay_ticks(s->set * TICKS_1MS);
		else
			rmw16(s->reg, s->clr, s->set);
	}
}

static uint16_t get(unsigned int n)
{
	return r16(host.base + n * 4);
}

static void put(unsigned int n, uint16_t v)
{
	w16(host.base + n * 4, v);
}

void sd_host(uint16_t bank, uint16_t timing, unsigned int gen, uint8_t busy)
{
	host.base = REG(bank, 0);
	host.timing = timing;
	host.width = 0;
	host.gen = gen;
	host.busy = busy;
	host.func = FUNC_SD;
	host.mode = MODE_CLK;
	host.ctl = 0;
	host.mmc = 0;
}

void sd_host_mmc(uint8_t func, uint16_t mode, uint16_t ctl)
{
	host.func = func;
	host.mode = mode;
	host.ctl = ctl;
	host.mmc = 1;
	put(EVENT_IRQ, 0);
	if (host.gen > 2) {
		put(SDIO_MODE, 0);
		put(SDIO_MODE + 1, 0);
	}
}

void sd_clock(int on)
{
	put(FUNC_CTL, FUNC_SD);
	rmw16(host.base + SD_MODE * 4, MODE_CLK, on ? MODE_CLK : 0);
}

void sd_width(unsigned int bits)
{
	host.width = bits == 8 ? MODE_8BIT : bits == 4 ? MODE_4BIT : 0;
}

static int wait_for(unsigned int n, uint16_t mask, uint16_t want, uint32_t ms)
{
	uint32_t start = ticks();

	while ((get(n) & mask) != want)
		if (ticks() - start > ms * TICKS_1MS)
			return -1;
	return 0;
}

void sd_reset(void)
{
	uint32_t ctl = host.base + SD_CTL * 4, rst = host.base + FCIE_RST * 4;

	rmw16(ctl, CTL_START, 0);
	rmw16(rst, RST_RELEASE, 0);
	wait_for(FCIE_RST, host.busy, host.busy, RESET_MS);
	rmw16(rst, 0, RST_RELEASE);
	wait_for(FCIE_RST, host.busy, 0, RESET_MS);
}

static void clear(unsigned int n, uint16_t bits)
{
	unsigned int i;

	for (i = 0; i < CLEAR_TRIES; i++) {
		put(n, get(n) | bits);
		if (!(get(n) & bits))
			break;
	}
}

static int wait_end(uint16_t want, uint32_t ms)
{
	uint32_t start = ticks();
	uint16_t ev;

	while (((ev = get(EVENT)) & want) != want) {
		if (want & EV_DATA && ev & EV_ERROR && get(SD_STS) & STS_ERRORS & ~STS_NO_CRC)
			return -1;
		if (ticks() - start > ms * TICKS_1MS)
			return -1;
	}
	return 0;
}

static void set_up(uint8_t idx, uint32_t arg, uint16_t kind, uint32_t to, uint16_t size,
		   uint16_t n)
{
	uint16_t rsp = kind & RSP_BITS;
	uint32_t len = (uint32_t)size * n;

	put(FIFO, 0x40 | idx | (arg >> 24) << 8);
	put(FIFO + 1, (arg >> 16 & 0xFF) | (arg >> 8 & 0xFF) << 8);
	put(FIFO + 2, arg & 0xFF);
	if (n) {
		put(BLK_SIZE, size);
		put(BLK_CNT, n);
		put(DMA_LEN, len);
		put(DMA_LEN + 1, len >> 16);
		put(DMA_ADDR, to - DRAM_BASE);
		put(DMA_ADDR + 1, (to - DRAM_BASE) >> 16);
		if (host.gen > 2)
			put(JOB_MODE, 0);
	}
	put(CMD_RSP_SIZE, CMD_BYTES | (rsp == RSP_LONG ? 16 : rsp ? 5 : 0));
	put(FUNC_CTL, host.func);
	if (host.gen > 1 && !host.mmc)
		put(JOB_PATH, 0);
	if (host.gen && !host.mmc)
		put(BOOT, 0);
	put(SD_MODE, host.mode | host.width | (n && !host.mmc ? MODE_STOP_CLK : 0));
	put(SD_CTL, rsp | host.ctl);
	if (!host.mmc)
		put(MMA_PRI, 3);
	put(DDR_MOD, host.timing);
	if (!host.mmc)
		delay_ticks(GAP_US * TICKS_1US);
	clear(SD_STS, STS_ERRORS);
	clear(EVENT, EV_ALL);
}

static int run(uint16_t kind, uint16_t n)
{
	uint16_t go = CTL_CMD | (n ? CTL_DATA : 0);

	if (host.gen)
		rmw16(host.base + SD_CTL * 4, 0, go);
	rmw16(host.base + SD_CTL * 4, 0, go | CTL_START);
	if (wait_end(EV_CMD | (n ? EV_DATA : 0), CMD_MS + (n ? DATA_MS - CMD_MS : 0)) ||
	    (kind & RSP_BUSY && wait_for(SD_STS, STS_DAT0, STS_DAT0, BUSY_MS))) {
		sd_reset();
		return -1;
	}
	if (kind & RSP_NO_CRC)
		put(SD_STS, STS_NO_CRC);
	return get(SD_STS) & STS_ERRORS ? -1 : 0;
}

int sd_job(uint8_t idx, uint32_t arg, uint16_t kind, uint32_t to, uint16_t size, uint16_t n)
{
	int bad;

	set_up(idx, arg, kind, to, size, n);
	bad = run(kind, n);
	if (n < 2 || bad)
		rmw16(host.base + SD_MODE * 4, MODE_CLK | MODE_STOP_CLK, 0);
	return bad;
}

uint32_t sd_answer(void)
{
	uint16_t a = get(FIFO), b = get(FIFO + 1), c = get(FIFO + 2);

	return (uint32_t)(a >> 8) << 24 | (b & 0xFF) << 16 | (b >> 8) << 8 | (c & 0xFF);
}

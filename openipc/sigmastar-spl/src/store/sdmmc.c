/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "sdmmc.h"
#include "sd_host.h"
#include "../../xz/xz_config.h"

#define V2_CHECK	0x1AA
#define V2_PATTERN	0xFF
#define OCR_READY	0x80000000u
#define OCR_BLOCKS	0x40000000u
#define OCR_VOLTS	0x001F8000
#define STATUS_ERRORS	0xE0380000u
#define SCR_4BIT	0x04
#define TRIES_READY	1000
#define TRIES_ANSWER	5
#define TRIES_READ	3
#define CLOCK_MS	60

static struct {
	uint32_t rca;
	uint8_t by_block;
	int8_t ready;
} card;

static int command(uint8_t idx, uint32_t arg, uint16_t kind)
{
	return sd_job(idx, arg, kind, 0, 0, 0);
}

static int app_command(uint8_t idx, uint32_t arg, uint16_t kind)
{
	if (command(55, card.rca, RSP_SHORT))
		return -1;
	return command(idx, arg, kind);
}

static int is_ready(uint32_t want)
{
	unsigned int i, silent = 0;

	for (i = 0; i < TRIES_READY && silent < TRIES_ANSWER; i++) {
		int bad = app_command(41, want | OCR_VOLTS, RSP_SHORT | RSP_NO_CRC);

		delay_ticks(TICKS_1MS);
		if (!bad && sd_answer() & OCR_READY)
			return 1;
		silent += !!bad;
	}
	return 0;
}

static int start_card(void)
{
	uint8_t *scr = (uint8_t *)SD_BUF;
	uint32_t blocks = 0;

	command(0, 0, RSP_NONE);
	if (!command(8, V2_CHECK, RSP_SHORT)) {
		if ((sd_answer() ^ V2_CHECK) & V2_PATTERN)
			return -1;
		blocks = OCR_BLOCKS;
	}
	if (!is_ready(blocks))
		return -1;
	card.by_block = blocks && sd_answer() & OCR_BLOCKS;
	if (command(2, 0, RSP_LONG) || command(3, 0, RSP_SHORT))
		return -1;
	card.rca = sd_answer() & 0xFFFF0000;
	if (command(7, card.rca, RSP_SHORT | RSP_BUSY))
		return -1;
	if (command(55, card.rca, RSP_SHORT) || sd_job(51, 0, RSP_SHORT, SD_BUF, 8, 1))
		scr[1] = 0;
	sd_steps(sd_slot.fast);
	if (scr[1] & SCR_4BIT && !app_command(6, 2, RSP_SHORT))
		sd_width(4);
	return card.by_block ? 0 : command(16, SECTOR, RSP_SHORT);
}

static void power_off(void)
{
	sd_clock(0);
	sd_steps(sd_slot.off);
}

int sd_init(void)
{
	int present;

	if (card.ready)
		return card.ready < 0 ? -1 : 0;
	card.ready = -1;
	card.rca = 0;
	xz_crc32_init();
	rmw16(REG(CHIPTOP, 0x50), 0x8000, 0);
	sd_host(sd_slot.bank, sd_slot.timing, sd_slot.gen, SD_RST_BUSY);
	sd_steps(sd_slot.setup);
	power_off();
	present = !(r16(sd_slot.detect) & sd_slot.detect_bit);
	if (present)
		sd_steps(sd_slot.slow);
	power_off();
	if (!present) {
		print("no SD card\r\n");
		return -1;
	}
	delay_ticks(sd_slot.off_ms * TICKS_1MS);
	sd_steps(sd_slot.on);
	delay_ticks(sd_slot.on_ms * TICKS_1MS);
	sd_clock(1);
	delay_ticks(CLOCK_MS * TICKS_1MS);
	sd_reset();
	if (start_card()) {
		power_off();
		print("the SD card does not answer\r\n");
		return -1;
	}
	print(card.by_block ? "SDHC card\r\n" : "SD card\r\n");
	card.ready = 1;
	return 0;
}

static int read_once(uint32_t at, uint32_t to, uint32_t n)
{
	int bad = 1;

	if (!sd_job(n > 1 ? 18 : 17, at, RSP_SHORT, to, SECTOR, n))
		bad = !!(sd_answer() & STATUS_ERRORS);
	if (n > 1)
		command(12, 0, RSP_SHORT | RSP_BUSY);
	return bad ? -1 : 0;
}

int sd_read(uint32_t at, void *to, uint32_t sectors)
{
	uint32_t n, tries;

	if (!card.by_block && (at > 0x7FFFFF || sectors > 0x800000 - at))
		return -1;
	for (; sectors; sectors -= n, at += n, to = (uint8_t *)to + n * SECTOR) {
		n = sectors < SD_MAX_SECTORS ? sectors : SD_MAX_SECTORS;
		for (tries = 0; read_once(card.by_block ? at : at * SECTOR,
					  (uint32_t)to, n); tries++)
			if (tries == TRIES_READ)
				return -1;
	}
	miu_flush();
	return 0;
}

static struct fat fs = {
	.read = sd_read,
	.buf = (uint8_t *)SD_BUF,
};

static uint32_t skip;

static int file_find(struct extent *e, int copy)
{
	if (copy > 0)
		return -1;
	fat_start(&fs);
	skip = 0;
	if (fat_find(&fs, e->name)) {
		if (CFG_CHAIN_CUST || fat_find(&fs, "IPL") || fs.size <= SOC_NOR_UBOOT)
			return -1;
		skip = SOC_NOR_UBOOT;
	}
	e->at = fs.file;
	e->size = fs.size - skip;
	print(skip ? "IPL" : e->name);
	print(" on the card, ");
	print_dec(fs.size);
	print(" bytes\r\n");
	return 0;
}

static int file_read(const struct extent *e, uint32_t from, uint32_t to, uint32_t len)
{
	(void)e;
	return fat_read(&fs, skip + from, (void *)to, len);
}

const struct store sd_store = {
	.name = "SD",
	.init = sd_init,
	.find = file_find,
	.read = file_read,
};

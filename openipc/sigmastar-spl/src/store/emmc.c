/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "sdmmc.h"
#include "sd_host.h"
#include "../../xz/xz_config.h"

#define BOOT_SOURCE	REG(0x0038, 0x70)
#define SOURCE_WIDE	0x0080
#define CORNER_BITS	REG(0x101F, 0x40)
#define BOOT_START	0xFFFFFFFAu
#define TRIES		2
#define UIMAGE_MAGIC	0x27051956
#define UIMAGE_OS	28
#define SIGNATURE	0x100
#define OS_UBOOT	17
#define TOP		(MMC_BUF + (uint32_t)mmc_slot.sectors * SECTOR)

static int8_t ready;

static int go_idle(uint32_t arg)
{
	return sd_job(0, arg, RSP_NONE, 0, 0, 0);
}

static int start(int wide)
{
	const struct mmc_slot *s = &mmc_slot;

	sd_steps(s->setup);
	sd_steps(s->pads[wide]);
	sd_steps(s->clock);
	sd_host(s->bank, r16(CORNER_BITS) & s->alt_bit ? s->timing_alt : s->timing, s->gen,
		MMC_RST_BUSY);
	sd_reset();
	sd_host_mmc(s->func, s->mode, s->ctl);
	sd_width(wide ? 8 : 4);
	if (s->idle != MMC_NO_IDLE)
		go_idle(s->idle);
	sd_steps(s->reset);
	return sd_job(0, BOOT_START, RSP_NONE, MMC_BUF, SECTOR, s->sectors);
}

int soc_bootpart_init(void)
{
	int wide = !!(r16(BOOT_SOURCE) & SOURCE_WIDE);
	unsigned int tries;

	if (ready)
		return ready < 0 ? -1 : 0;
	ready = -1;
	if (!mmc_slot.pads[wide])
		return -1;
	for (tries = 0; start(wide); tries++)
		if (tries == TRIES - 1) {
			go_idle(0);
			return -1;
		}
	go_idle(0);
	miu_flush();
	xz_crc32_init();
	ready = 1;
	return 0;
}

int soc_bootpart_read(uint32_t from, uint32_t to, uint32_t len)
{
	uint32_t size = mmc_slot.sectors * SECTOR;

	if (ready <= 0 || from > size || len > size - from)
		return -1;
	memcpy((void *)to, (const void *)(MMC_BUF + from), len);
	return 0;
}

static uint32_t stage_len(const uint8_t *p)
{
	return p[8] | p[9] << 8 | (uint32_t)p[10] << 16;
}

/* the image at an address or behind a signature there; signed or not depends on the build */
static uint32_t image_at(uint32_t at)
{
	uint32_t end = at + 2 * SIGNATURE;

	for (; at <= end && at <= TOP - UIMAGE_HDR; at += SIGNATURE) {
		const uint8_t *p = (const uint8_t *)at;

		if (get_le32(p + 4) == CUST_MAGIC || get_be32(p) == UIMAGE_MAGIC)
			return at;
	}
	return 0;
}

static int find(struct extent *e, int copy)
{
	uint32_t at = image_at(MMC_BUF + stage_len((const uint8_t *)MMC_BUF)), len;
	const uint8_t *p = (const uint8_t *)at;

	if (copy > 0 || !at)
		return -1;
	if (get_le32(p + 4) == CUST_MAGIC) {
		if (CFG_CHAIN_CUST) {
			e->at = at - MMC_BUF;
			return 0;
		}
		at = image_at(at + stage_len(p));
	}
	for (; at; at = image_at(at + UIMAGE_HDR + len)) {
		p = (const uint8_t *)at;
		len = get_be32(p + 12);
		if (get_be32(p) != UIMAGE_MAGIC || len > TOP - at)
			return -1;
		if (p[UIMAGE_OS] == OS_UBOOT) {
			e->at = at - MMC_BUF;
			return 0;
		}
	}
	return -1;
}

static int read(const struct extent *e, uint32_t from, uint32_t to, uint32_t len)
{
	return soc_bootpart_read(e->at + from, to, len);
}

const struct store emmc_store = {
	.name = "eMMC",
	.init = soc_bootpart_init,
	.find = find,
	.read = read,
};

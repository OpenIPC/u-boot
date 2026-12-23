/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "nand.h"
#include "../../xz/xz_config.h"

#ifdef SOC_NAND_FCIE

#define FCIE(n)		REG(SOC_NAND_FCIE, n)
#define FCIE_IMI	REG(SOC_NAND_FCIE + 3, 0x30)

#define RAW		NAND_ECC_RAW
#define RAW_SPARE	NAND_ECC_RAW_SPARE
#define FIXED		(RAW + 0x2000)
#define FIXED_SPARE	(FIXED + NAND_PAGE_MAX)
#define DMA_OFFSET	0x0FFFFFFF

#define SECTOR		512
#define DECODE		0x8898
#define ENCODE		0x8890
#define ENGINE_DONE	0x0001
#define ENGINE_BUSY	0x0400

/* page, its spare bytes, sector, correctable bits, spare bytes a sector, controller's codes */
static const struct {
	uint16_t page, spare, per_sector;
	uint8_t page_code, bits_code;
} kinds[NAND_ECC_KINDS] = {
	{ 2048,  64, 16, 1, 0 },
	{ 2048, 128, 32, 1, 0 },
	{ 2048, 128, 32, 1, 2 },
	{ 4096, 128, 16, 2, 0 },
	{ 4096, 256, 32, 2, 0 },
	{ 4096, 256, 32, 2, 2 },
};

static uint8_t kind;

static void reset(void)
{
	uint32_t start = ticks();

	w16(FCIE(0x3F), 0xFFFE);
	while ((r16(FCIE(0x3F)) & 0x1C) != 0x1C)
		if (ticks() - start > 2 * TICKS_1MS)
			return;
	w16(FCIE(0x3F), 1);
	while (r16(FCIE(0x3F)) & 0x1C)
		if (ticks() - start > 4 * TICKS_1MS)
			return;
}

static void dram_only(void)
{
	w16(FCIE(0x37), 0);
	rmw16(FCIE_IMI, 0, 0xFFEF);
}

int nand_ecc_use(unsigned int n)
{
	if (n >= NAND_ECC_KINDS)
		return -1;
	kind = n;
	w16(REG(CLKGEN, 0x44), 8);
	w16(REG(CLKGEN, 0x4B), 4);
	rmw16(REG(CLKGEN, 0x4B), 0, 0x40);
	rmw16(REG(0x1133, 0x25), 0, 0x20);
	reset();
	reset();
	w16(FCIE(0x50), kinds[n].page_code | kinds[n].bits_code << 3);
	w16(FCIE(0x49), kinds[n].spare);
	w16(FCIE(0x48), kinds[n].per_sector);
	w16(FCIE(0x63), 0x11);
	w16(FCIE(0x58), 4);
	w16(FCIE(0x61), 1);
	w16(FCIE(0x7C), 0);
	w16(FCIE(0x7D), kinds[n].per_sector);
	dram_only();
	return 0;
}

static void address(uint32_t reg, uint32_t a)
{
	a &= DMA_OFFSET;
	w16(reg, a);
	w16(reg + 4, a >> 16);
}

static void bridge(uint32_t reg, uint32_t a)
{
	a &= DMA_OFFSET;
	w16(reg, a >> 4);
	w16(reg + 4, a >> 20);
}

static int engine(uint16_t mode, uint16_t sectors, uint32_t main, uint32_t spare)
{
	uint32_t start = ticks();

	bridge(FCIE(0x78), RAW);
	bridge(FCIE(0x7A), RAW_SPARE);
	rmw16(FCIE(0x7D), 0, 0x100);
	address(FCIE(mode == DECODE ? 0x64 : 0x66), main);
	w16(FCIE(0x76), 0);
	address(FCIE(mode == DECODE ? 0x68 : 0x6A), spare);
	w16(FCIE(0x77), 0);
	w16(FCIE(0x47), (sectors - 1) << 1 | 1);
	w16(FCIE(0x43), 0x20);
	w16(FCIE(0x44), mode);
	rmw16(FCIE(0x45), 0, 1);
	while (!(r16(FCIE(0x60)) & ENGINE_DONE) || r16(FCIE(0x7D)) & ENGINE_BUSY)
		if (ticks() - start > 50 * TICKS_1MS) {
			print("NAND ECC timed out\r\n");
			return -1;
		}
	w16(FCIE(0x60), ENGINE_DONE);
	w16(FCIE(0x47), 0);
	return 0;
}

/* reads whole pages: the spare bytes are only right once decoded with their sectors */
int nand_ecc_read(uint32_t page, uint32_t column, uint32_t to, uint32_t len)
{
	const uint32_t sectors = kinds[kind].page / SECTOR;
	const uint32_t at = nand_column(page, 0), in_page = kinds[kind].page;
	uint32_t n = column < in_page ? in_page - column : 0;
	int ret;

	if (column + len > in_page + kinds[kind].spare)
		return NAND_NO_CHIP;
	if (nand_cache_read(at, RAW, in_page) ||
	    nand_cache_read(at | in_page, RAW_SPARE, kinds[kind].spare))
		return NAND_NO_CHIP;
	miu_flush();
	rmw16(FCIE(0x7D), 0x0200, 0);
	dram_only();
	if (engine(DECODE, sectors, FIXED, FIXED_SPARE))
		return NAND_NO_CHIP;
	ret = r16(FCIE(0x53)) & 3;
	if (n > len)
		n = len;
	memcpy((void *)to, (const void *)(FIXED + column), n);
	memcpy((void *)(to + n), (const void *)(FIXED_SPARE + column + n - in_page), len - n);
	return ret == 3 ? NAND_OK : ret;
}

#if NAND_WRITES
uint32_t nand_ecc_spare(void)
{
	return kinds[kind].spare;
}

/* a whole page at NAND_ECC_RAW, what is not given being FFh */
int nand_ecc_encode(uint32_t from, uint32_t column, uint32_t len)
{
	const uint32_t in_page = kinds[kind].page;

	if (column + len > in_page)
		return -1;
	memset((void *)FIXED, 0xFF, in_page);
	memset((void *)FIXED_SPARE, 0xFF, kinds[kind].spare);
	memset((void *)RAW_SPARE, 0xFF, kinds[kind].spare);
	memcpy((void *)(FIXED + column), (const void *)from, len);
	miu_flush();
	rmw16(FCIE(0x7D), 0, 0x0200);
	dram_only();
	return engine(ENCODE, in_page / SECTOR, FIXED, FIXED_SPARE);
}
#endif

#else
int nand_ecc_use(unsigned int n)
{
	(void)n;
	return -1;
}

int nand_ecc_read(uint32_t page, uint32_t column, uint32_t to, uint32_t len)
{
	(void)page;
	(void)column;
	(void)to;
	(void)len;
	return NAND_NO_CHIP;
}

#if NAND_WRITES
uint32_t nand_ecc_spare(void)
{
	return 0;
}

int nand_ecc_encode(uint32_t from, uint32_t column, uint32_t len)
{
	(void)from;
	(void)column;
	(void)len;
	return -1;
}
#endif
#endif

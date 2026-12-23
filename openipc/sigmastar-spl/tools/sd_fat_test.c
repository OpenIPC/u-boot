/* SPDX-License-Identifier: GPL-2.0-or-later */
/* sd_fat_test IMAGE NAME WANT [ROUNDS]: src/store/fat.c on this machine, for sd_fat_test.py */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sdmmc.h"

#define READS_MAX	400000

static uint8_t *disk, *want, *clean;
static uint32_t sectors, reads;

static int disk_read(uint32_t at, void *to, uint32_t n)
{
	if (++reads > READS_MAX) {
		fprintf(stderr, "does not end\n");
		exit(3);
	}
	if (at >= sectors || n > sectors - at || !n || n > SD_MAX_SECTORS)
		return -1;
	memcpy(to, disk + (size_t)at * SECTOR, (size_t)n * SECTOR);
	return 0;
}

static uint8_t *load(const char *path, size_t *size)
{
	FILE *f = fopen(path, "rb");
	uint8_t *p;

	if (!f || fseek(f, 0, SEEK_END))
		exit(2);
	*size = ftell(f);
	rewind(f);
	p = malloc(*size + 1);
	if (fread(p, 1, *size, f) != *size)
		exit(2);
	fclose(f);
	return p;
}

static uint32_t rnd(void)
{
	static uint32_t x = 2463534242u;

	x ^= x << 13;
	x ^= x >> 17;
	return x ^= x << 5;
}

static uint8_t *aligned(size_t size)
{
	return aligned_alloc(64, (size + 127) & ~(size_t)63);
}

/* 0 when the file is there and whole */
static int attempt(const char *name, const uint8_t *want, size_t size)
{
	uint8_t *buf = aligned(2 * SECTOR), *to;
	struct fat f = { .read = disk_read, .buf = buf };
	int bad = -1;
	uint32_t len, at, n;

	reads = 0;
	fat_start(&f);
	if (!fat_find(&f, name)) {
		len = f.size < 0x200000 ? f.size : 0x200000;
		to = malloc(len + 64);
		bad = -2;
		if (!fat_read(&f, 0, (uint8_t *)(((uintptr_t)to + 63) & ~(uintptr_t)63), len))
			bad = f.size == size &&
			      !memcmp((void *)(((uintptr_t)to + 63) & ~(uintptr_t)63), want, size) ?
			      0 : -3;
		for (n = 0; !bad && n < 200; n++) {
			at = rnd() % size;
			len = rnd() % (size - at) + 1;
			if (n & 1)
				len = len % 1500 + 1 < size - at ? len % 1500 + 1 : len;
			if (fat_read(&f, at, to + n % 64, len) || memcmp(to + n % 64, want + at, len))
				bad = -4;
		}
		if (!bad && (!fat_read(&f, 1, to, size) || !fat_read(&f, size, to, 1)))
			bad = -5;
		free(to);
	}
	free(buf);
	return bad;
}

int main(int argc, char **argv)
{
	size_t size, disk_size, meta;
	unsigned int i, k, rounds = argc > 4 ? atoi(argv[4]) : 0, found = 0;
	int r;

	disk = load(argv[1], &disk_size);
	want = load(argv[3], &size);
	sectors = disk_size / SECTOR;
	if (!rounds) {
		r = attempt(argv[2], want, size);
		printf("%d\n", r);
		return r ? 1 : 0;
	}
	/* damage the first 2 MiB: tables, boot sectors, directories */
	meta = disk_size < 0x200000 ? disk_size : 0x200000;
	clean = malloc(meta);
	memcpy(clean, disk, meta);
	for (i = 0; i < rounds; i++) {
		for (k = rnd() % 12 + 1; k; k--) {
			uint32_t spot = rnd() % 4, at;

			at = spot == 0 ? rnd() % SECTOR : spot == 1 ? 446 + rnd() % 64 :
			     spot == 2 ? 2048 * SECTOR + rnd() % 64 : rnd() % meta;
			if (at < meta)
				disk[at] = rnd() & 1 ? rnd() : rnd() & 1 ? 0xFF : 0;
		}
		found += !attempt(argv[2], want, size);
		memcpy(disk, clean, meta);
	}
	printf("%u of %u still load\n", found, rounds);
	return 0;
}

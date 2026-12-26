/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "soc_priv.h"
#include "../../../xz/xz_config.h"

#define BOOT_SOURCE	REG(DIDKEY, 0x70)
#define SOURCE_ANY	0x54BE
#define SOURCE_SD_NOR	0x0020
#define SOURCE_NOR	0x0002
#define SOURCE_SD_NAND	0x0010
#define SOURCE_NAND	0x0004
#define SOURCE_EMMC8	0x0088
#define SOURCE_EMMC4	0x0408
#define SOURCE_USB	0x1000
#define ROM_SERIAL	0x1C06

/* where the SDK's kernel looks for the boot times besides 0xA000F000 */
#define TIMES		0xA000F000u
#define TIMES_KEPT	0x20002000u
#define TIMES_SIZE	(4 + 25 * 40)

#define UIMAGE_MAGIC	0x27051956
#define UIMAGE_COMP	31
#define IPL_SLOT	0xC000
#define DRAM_BASE	0x20000000u
#define TFA_ROOM	0x20000
#define TFA_BUF		0x23A00000u
#define SBOT_TAIL	0x20


static uint32_t secure_base, secure_entry, next_entry;

/* 104 and 133 MHz come from a synthesiser of their own */
static void nor_synth(uint32_t set, uint8_t a, uint8_t b, uint8_t c)
{
	w16(REG(FLASH_PLL, 0x00), set);
	w16(REG(FLASH_PLL, 0x01), set >> 16);
	w16(REG(FLASH_PLL, 0x36), 0);
	w16(REG(FLASH_PLL, 0x32), 1);
	w16(REG(FLASH_PLL, 0x33), 0);
	w16(REG(FLASH_PLL, 0x34), a);
	w16(REG(FLASH_PLL, 0x35), b);
	w16(REG(FLASH_PLL, 0x37), c);
	w16(REG(FLASH_PLL, 0x31), 1);
}

void soc_nor_clock(uint8_t mhz)
{
	int synth = mhz >= 133 || (mhz >= 104 && mhz < 108);

	if (mhz >= 133)
		nor_synth(0x19FC27, 0, 4, 2);
	else if (synth)
		nor_synth(0x427627, 2, 0, 0);
	rmw8(REG(SOC_QSPI, 0x47), 1, 0);
	rmw8(REG(SOC_FSP, 0x03), 1, 0);
	if (!synth)
		rmw16(REG(CLKGEN, 0x32), 0x0C00, mhz >= 108 ? 0x0800 : mhz >= 86 ? 0x0400 : 0x0C00);
	w8(REG(FLASH_CLK, 0x2A), synth ? 4 : 0);
	rmw8(REG(FLASH_CLK, 0x2A), 0, 0x10);
}

void soc_nor_setup(void)
{
	soc_nor_clock(54);
}

#if CFG_NAND
/* no timer may end a transfer: spinand.c selects the chip in software */
void soc_nand_setup(void)
{
	soc_flash_clocks();
	soc_nor_clock(54);
	w16(REG(SOC_QSPI, 0x67), 0x4000);
}
#endif

/* the chip has no write pipe before the DRAM */
void miu_flush(void)
{
}

int soc_auth_fused(void)
{
	return r16(BOOT_SOURCE) & 1;
}

void soc_uart_progress(int at, uint32_t n)
{
	(void)at;
	(void)n;
}

static void nor_release(void)
{
	w16(REG(SOC_QSPI, 0x66), 0x30);
	w16(REG(SOC_QSPI, 0x67), 0x8000);
	rmw8(REG(SOC_QSPI, 0x0A), 3, 0);
}

void leave_marks(void)
{
	w16(REG(0x1122, 0x00), 0x9D);
	if (!(r16(REG(CORNER, 0x30)) & 0x200))
		w16(REG(0x1018, 0x1F), 0x9D);
}

/* until U-Boot runs, which stops it */
static void watchdog_start(void)
{
	uint32_t n = CFG_BOOT_WATCHDOG * WDT_HZ;

	w16(REG(WDT, 0x00), 1);
	rmw16(REG(WDT, 0x09), 0xFF00, 0);
	w16(REG(WDT, 0x05), n >> 16);
	w16(REG(WDT, 0x04), n);
	w16(REG(WDT, 0x00), 1);
}

/* the last code: the monitor enters its first argument as the normal world */
static void __attribute__((noreturn)) next_stage(void)
{
	void (*monitor)(uint32_t next, uint32_t r1, uint32_t arm, uint32_t r3) =
		(void (*)(uint32_t, uint32_t, uint32_t, uint32_t))secure_entry;

	if (CFG_BOOT_TIMES)
		memcpy((void *)TIMES_KEPT, (const void *)TIMES, TIMES_SIZE);
	mmu_off();
	if (!secure_entry)
		jump_arm(next_entry);
	monitor(next_entry, 0, 1, 0);
	for (;;)
		;
}

#if CFG_TFA

static int is_sbot(const uint8_t *hdr)
{
	return !memcmp(hdr + 32, "sbot", 4);
}

/* a plain image, position independent; its CRC field is cleared */
static const char *tfa_header(uint8_t *hdr, uint32_t room, uint32_t *size, uint32_t *crc)
{
	uint32_t hcrc = get_be32(hdr + 4), entry = get_be32(hdr + 20) - get_be32(hdr + 16);

	if (get_be32(hdr) != UIMAGE_MAGIC)
		return "no TF-A image";
	*size = get_be32(hdr + 12);
	*crc = get_be32(hdr + 24);
	memset(hdr + 4, 0, 4);
	if (xz_crc32(hdr, UIMAGE_HDR, 0) != hcrc)
		return "bad TF-A header CRC";
	if (hdr[UIMAGE_COMP] || *size > TFA_ROOM || *size + UIMAGE_HDR > room || entry >= *size)
		return "bad TF-A image";
	secure_entry = secure_base + entry;
	return 0;
}

static const char *tfa_read(const struct store *from, const struct extent *e)
{
	uint8_t *hdr = (uint8_t *)HEADER_ADDR, *data = (uint8_t *)TFA_BUF;
	uint32_t size, crc, tail;
	const char *why;

	if (from->read(e, 0, HEADER_ADDR, UIMAGE_HDR))
		return "TF-A does not read";
	why = tfa_header(hdr, e->size, &size, &crc);
	if (why)
		return why;
	if (from->read(e, UIMAGE_HDR, TFA_BUF, size))
		return "TF-A does not read";
	if (auth_wanted()) {
		tail = SOC_AUTH_SIG + SBOT_TAIL;
		if (!is_sbot(hdr) || size <= tail)
			return "TF-A is not signed";
#if CFG_AUTH
		if (auth_check(TFA_BUF, size - tail, auth_own_key()))
			return "TF-A signature";
#endif
	}
	if (is_sbot(hdr)) {
		why = tfa_header(data, size, &size, &crc);
		if (why)
			return why;
		data += UIMAGE_HDR;
	}
	if (xz_crc32(data, size, 0) != crc)
		return "bad TF-A data CRC";
	memset((void *)secure_base, 0, TFA_ROOM);
	memcpy((void *)secure_base, data, size);
	return 0;
}

static int tfa_find(const struct store *from, struct extent *e)
{
	uint8_t *hdr = (uint8_t *)HEADER_ADDR;

	if (!from->find || from->find(e, -1))
		return -1;
	if (!CFG_EMMC || from != &emmc_store)
		return 0;
	/* no names in an eMMC boot partition: TF-A follows U-Boot */
	if (from->read(e, 0, HEADER_ADDR, UIMAGE_HDR))
		return -1;
	e->at += UIMAGE_HDR + get_be32(hdr + 12);
	e->size = TFA_ROOM;
	return 0;
}

static const char *tfa_load(const struct store *from)
{
	struct extent e = { .name = "TF_A", .size = TFA_ROOM };
	const char *why;

	if (from->init && from->init())
		return "no TF-A, the boot device does not answer";
	if (tfa_find(from, &e))
		return "no TF-A partition";
	why = tfa_read(from, &e);
	if (why)
		secure_entry = 0;
	return why;
}

#endif

#if CFG_CHAIN_CUST

#define SHARED		0x22440000u
#define SHARED_END	0x23300000u
#define SHARED_MAGIC	0x2E4D4853	/* "SHM." */
#define MIU_BLOCK	(SHARED + 0x60)
#define SERIAL_BUF	(SHARED + 0x80)
#define NOR_RECORD	0xA0010000u
#define TABLES		(SERIAL_BUF + 0x100000)
#define RECORDS		(TABLES + 0x1000)
#define IMAGE_BUF	(RECORDS + 0x40)
#define SHARED_NEXT	(IMAGE_BUF + 0x800000)
#define TABLE_SIZE	0x800
#define TABLE_LAST	0x40000

struct shared {
	uint32_t magic, count, next, end;
	struct {
		uint32_t tag, at;
	} block[5];
};

/* IPL_CUST looks up the flash tables, its log and its buffers here */
static int share(uint32_t dram_size)
{
	static const struct shared head = {
		SHARED_MAGIC, 5, SHARED_NEXT, SHARED_END,
		{ { 0x4D495541, MIU_BLOCK }, { 0x55415254, SERIAL_BUF }, { 0x43495342, TABLES },
		  { 0x5245432E, RECORDS }, { 0x494D472E, IMAGE_BUF } },
	};
	uint32_t bond = r16(REG(CHIPTOP, 0x48)) & 0x3F;
	const uint32_t miu[] = { bond, 2, dram_size, 0, bond & ~4u ? 1 : 2, 266 };
	uint32_t at, to = TABLES;

	memcpy((void *)SHARED, &head, sizeof(head));
	memset((void *)MIU_BLOCK, 0, SERIAL_BUF - MIU_BLOCK);
	memcpy((void *)MIU_BLOCK, miu, sizeof(miu));
	memset((void *)TABLES, 0, IMAGE_BUF - TABLES);
	*(uint32_t *)RECORDS = TIMES_KEPT;
	for (at = IPL_SLOT; at < TABLE_LAST; at += TABLE_SIZE) {
		if (nor_read(at, TABLES + TABLE_SIZE, TABLE_SIZE))
			return -1;
		if (!memcmp((void *)(TABLES + TABLE_SIZE), "SSTARSEMICIS0001", 16)) {
			/* nor_init() may have taken another record from the chip list */
			if (!memcmp((void *)NOR_RECORD, "NRIF", 4))
				memcpy((void *)(TABLES + 0x100), (void *)NOR_RECORD, 0x300);
			return 0;
		}
		if (to == TABLES && !memcmp((void *)(TABLES + TABLE_SIZE + 0x100), "NRIF", 4)) {
			memcpy((void *)TABLES, (void *)(TABLES + TABLE_SIZE), TABLE_SIZE);
			to = 0;
		}
	}
	return -1;
}

#endif

static const struct store *boot_store(uint16_t source)
{
	switch (source) {
	case 0:
	case SOURCE_NOR:
	case SOURCE_SD_NOR:
		return &nor_store;
	case SOURCE_NAND:
	case SOURCE_SD_NAND:
		return CFG_NAND ? &nand_store : 0;
	case SOURCE_EMMC4:
	case SOURCE_EMMC8:
		return CFG_EMMC ? &emmc_store : 0;
	case SOURCE_USB:
		return CFG_USB ? &usb_store : 0;
	}
	return 0;
}

static const char *monitor_prepare(const struct store *from, uint32_t entry)
{
#if CFG_TFA
	const struct store *flash = boot_store(r16(BOOT_SOURCE) & SOURCE_ANY);
	const char *why = 0;

	if (!flash || (CFG_USB && flash == &usb_store))
		flash = &nor_store;
	if (CFG_SD && from == &sd_store)
		why = tfa_load(from);
	if (!secure_entry)
		why = tfa_load(flash);
	if (why && auth_wanted())
		return why;
	if (why) {
		print(why);
		print(", Linux will have no PSCI\r\n");
	}
#else
	(void)from;
	memcpy((void *)secure_base, monitor_image, monitor_image_end - monitor_image);
	secure_entry = secure_base;
#endif
	next_entry = entry;
	leave_marks();
	nor_release();
	return 0;
}

#if CFG_FAST_BOOT
void __attribute__((noreturn)) system_start(const struct store *from, uint32_t entry)
{
	const char *why;

	urdma_on();
	why = monitor_prepare(from, entry);
	if (why)
		halt(why);
#if CFG_FAST_BOOT == 3
	if (!secure_entry)
		halt("no TF-A to start the second core");
#endif
	uart_drain();
	next_stage();
}
#endif

const char *soc_load(uint32_t dram_size, uint32_t *entry)
{
	uint16_t source = r16(BOOT_SOURCE) & SOURCE_ANY;
	const struct store *from = boot_store(source);
	const char *why = "";

	/* the last 128 KiB: Linux is given all the memory below */
	secure_base = DRAM_BASE + dram_size - TFA_ROOM;
	if (auth_wanted() && r16(SOC_KEY_FUSE) & SOC_KEY_EC)
		return "signed with an elliptic curve key, only RSA is supported";
	if (CFG_UART_LOAD && r16(REG(MAILBOX, 0x03)) == ROM_SERIAL) {
		urdma_off();
		why = store_load(&uart_store, dram_size, entry);
		urdma_on();
	} else if (!from) {
		print("boot source ");
		print_hex(source, 4);
		return " is not built in";
	} else {
		if (CFG_AB_SLOTS && from == &nor_store)
			slots_select(from);
#if CFG_FAST_BOOT
		if (!auth_wanted()) {
			urdma_off();
			fast_start(from, dram_size);
			urdma_on();
		}
#endif
		if (CFG_SD && source & (SOURCE_SD_NOR | SOURCE_SD_NAND)) {
			why = store_load(&sd_store, dram_size, entry);
			if (!why)
				from = &sd_store;
		}
		if (why)
			why = store_load(from, dram_size, entry);
	}
	if (why)
		return why;
#if CFG_CHAIN_CUST
	if (*entry == SOC_CUST_ADDR && share(dram_size))
		return "no flash tables for IPL_CUST";
#endif
	why = monitor_prepare(from, *entry);
	*entry = (uint32_t)next_stage;
	if (!why && CFG_BOOT_WATCHDOG)
		watchdog_start();
	return why;
}

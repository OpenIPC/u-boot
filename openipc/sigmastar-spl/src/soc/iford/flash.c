/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "../../store/nand.h"
#include "regs.h"
#include "soc_priv.h"
#include "../../../xz/xz_config.h"

#define BOOT_SOURCE	REG(DIDKEY, 0x70)
#define SOURCE_ANY	0x54BE
#define SOURCE_NOR	0x0002
#define SOURCE_SD_NOR	0x0020
#define SOURCE_NAND	0x0004
#define SOURCE_SD_NAND	0x0010
#define SOURCE_EMMC8	0x0088
#define SOURCE_EMMC4	0x0408
#define SOURCE_USB	0x1000
#define ROM_SERIAL	0x1C06

/* where Linux and the SDK's tools look for the boot times */
#define TIMES		0xA000F000u
#define TIMES_KEPT	0x20002000u
#define TIMES_SIZE	(4 + 25 * 40)

#define READ_QUAD	0x6B
#define READ_DUAL_DTR	0xBD
#define READ_QUAD_DTR	0xED

extern const struct store sd_store, emmc_store, usb_store;

void soc_nor_setup(void)
{
}

#define SPI_PLL(n)	REG(0x1039, n)

static void pll_start(uint32_t set, uint16_t in, uint16_t loop, uint16_t post)
{
	w16(SPI_PLL(0x00), set);
	w16(SPI_PLL(0x01), set >> 16);
	w16(SPI_PLL(0x36), 0);
	w16(SPI_PLL(0x32), 1);
	w16(SPI_PLL(0x33), 0);
	w16(SPI_PLL(0x34), in);
	w16(SPI_PLL(0x35), loop);
	w16(SPI_PLL(0x37), post);
	w16(SPI_PLL(0x31), 1);
}

void soc_nor_clock(uint8_t mhz)
{
	uint8_t from_pll = 0;

	if (mhz >= 133) {
		pll_start(0x19FC27, 0, 4, 2);
		from_pll = 4;
	} else if (mhz >= 108) {
		w8(REG(CLKGEN, 0x32), 8);
	} else if (mhz >= 104) {
		pll_start(0x427627, 2, 0, 0);
		from_pll = 4;
	} else {
		w8(REG(CLKGEN, 0x32), mhz >= 86 ? 4 : 0xC);
	}
	w8(REG(QSPI_PAD, 0x2A), from_pll);
	rmw8(REG(QSPI_PAD, 0x2A), 0, 0x10);
	rmw8(REG(SOC_QSPI, 0x47), 1, 0);
}

/* the chip select by hand, its timings by the controller */
static void flash_timings(void)
{
	w16(REG(SOC_QSPI, 0x66), 0x18);
	w16(REG(SOC_QSPI, 0x67), 0x8000);
}

void soc_nand_setup(void)
{
	soc_flash_clocks();
	rmw8(REG(SOC_QSPI, 0x0A), 1, 0);
	flash_timings();
}

#if CFG_NAND

/* records of fast chips ask for reads at double data rate: these are done at single rate */
void soc_nand_clock(uint8_t mhz)
{
	struct nand_op *read = nand.more ? (struct nand_op *)&nand.more->read : 0;

	if (read && (read->cmd == READ_QUAD_DTR || read->cmd == READ_DUAL_DTR)) {
		read->cmd = READ_QUAD;
		read->dummy = 8;
	}
	soc_nor_clock(mhz);
}

#endif

/* no pipe to flush here, Linux does not either */
void miu_flush(void)
{
	asm volatile("dsb");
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

extern uint8_t __monitor_start[], __monitor_end[], __monitor_load[];
extern uint32_t handoff_start[], handoff_entry, handoff_optee, handoff_args[];

static struct system first = { .normal = 1 };

/* the reads of the next stage expect the chip select and the timings to be automatic */
static void flash_idle(void)
{
	rmw8(REG(SOC_QSPI, 0x0A), 1, 0);
	rmw8(REG(SOC_QSPI, 0x0A), 2, 0);
	flash_timings();
}

static int monitor_there;

uint32_t monitor_install(uint32_t entry, uint32_t optee)
{
	/* once: the second core may be in it already */
	if (!CFG_FAST_BOOT || !monitor_there) {
		gic_init();
		w16(REG(0x1122, 0x00), 0x9D);
		if (!(r16(REG(0x101F, 0x30)) & 0x0200))
			w16(REG(0x1018, 0x1F), 0x9D);
		if (CFG_BOOT_TIMES)
			memcpy((void *)TIMES_KEPT, (const void *)TIMES, TIMES_SIZE);
		memcpy(__monitor_start, __monitor_load, __monitor_end - __monitor_start);
		monitor_there = 1;
	}
	*(volatile uint32_t *)&handoff_entry = entry;
	if (CFG_OPTEE)
		*(volatile uint32_t *)&handoff_optee = optee;
#if CFG_FAST_BOOT
	memcpy(handoff_args, &first.normal, sizeof(first) - sizeof(first.entry));
#endif
	miu_flush();
	asm volatile("mcr p15, 0, %0, c7, c5, 0; dsb; isb" : : "r" (0));
	return (uint32_t)handoff_start;
}

static uint32_t handoff_install(uint32_t entry, uint32_t optee)
{
	flash_idle();
	rmw16(REG(PM_VID, 0x60), 1, 0);
	soc_pm_clocks();
	return monitor_install(entry, optee);
}

#if CFG_CHAIN_CUST

#define SHARED		0x22440000u
#define SHARED_END	0x23D00000u
#define SHARED_MAGIC	0x2E4D4853	/* "SHM." */
#define RECORDS		(SHARED + 0x90)
#define TABLES		(SHARED + 0x5D0)
#define ENV_BLOCK	(SHARED + 0x15D0)
#define ENV_FLASH	(SHARED + 0x2610)
#define ENV_SIZE	0x1000
#define IMAGE_BUF	(SHARED + 0x3640)
#define IMAGE_SIZE	0x800000
#define TABLE_SIZE	0x800
#define TABLE_FIRST	0x1000
#define TABLE_LAST	0x40000

struct shared {
	uint32_t magic, count, next, end;
	struct {
		uint32_t tag, at;
	} block[5];
};

/* IPL_CUST looks up its log, the flash tables, an (empty) environment and a buffer here */
static int share(void)
{
	static const struct shared head = {
		SHARED_MAGIC, 5, IMAGE_BUF + IMAGE_SIZE, SHARED_END,
		{ { 0x5245432E, RECORDS }, { 0x43495342, TABLES }, { 0x454E5642, ENV_BLOCK },
		  { 0x454E5646, ENV_FLASH }, { 0x494D472E, IMAGE_BUF } },
	};
	uint32_t at, chip = 0;

	memset((void *)SHARED, 0, ENV_FLASH - SHARED);
	memset((void *)ENV_FLASH, 0xFF, ENV_SIZE);
	memcpy((void *)SHARED, &head, sizeof(head));
	for (at = TABLE_FIRST; at < TABLE_LAST; at += TABLE_SIZE) {
		if (nor_read(at, TABLES, TABLE_SIZE))
			return -1;
		if (!memcmp((void *)TABLES, "SSTARSEMICIS0001", 16))
			return chip ? 0 : -1;
		if (!chip && !memcmp((void *)(TABLES + 0x100), "NRIF", 4)) {
			chip = at;
			memcpy((void *)(TABLES + TABLE_SIZE), (void *)TABLES, TABLE_SIZE);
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

static const char *optee_prepare(const struct store *from, uint32_t dram_size, uint32_t *optee)
{
#if CFG_OPTEE
	const struct store *flash = boot_store(r16(BOOT_SOURCE) & SOURCE_ANY);
	const char *why = optee_load(from, dram_size, optee);

	if (why && flash && flash != from)
		why = optee_load(flash, dram_size, optee);
	if (why && auth_wanted())
		return why;
	if (why) {
		print(why);
		print("\r\n");
	}
#else
	(void)from;
	(void)dram_size;
	(void)optee;
#endif
	return 0;
}

const char *soc_load(uint32_t dram_size, uint32_t *entry)
{
	uint16_t source = r16(BOOT_SOURCE) & SOURCE_ANY;
	const struct store *from = boot_store(source);
	const char *why = "";
	uint32_t optee = 0;

	if (CFG_UART_LOAD && r16(REG(MAILBOX, 0x03)) == ROM_SERIAL) {
		why = store_load(&uart_store, dram_size, entry);
	} else if (!from) {
		print("boot source ");
		print_hex(source, 4);
		return " is not built in";
	} else {
		if (CFG_SD && source & (SOURCE_SD_NOR | SOURCE_SD_NAND)) {
			why = store_load(&sd_store, dram_size, entry);
			if (!why)
				from = &sd_store;
		}
		if (CFG_OVERDRIVE)
			overdrive(from);
		if (CFG_AB_SLOTS && from == &nor_store)
			from = slots_store();
		if (CFG_FAST_BOOT && why && !auth_wanted() &&
		    systems_load(from, dram_size, &first)) {
			*entry = handoff_install(first.entry, 0);
			return 0;
		}
		if (why)
			why = store_load(from, dram_size, entry);
	}
#if CFG_CHAIN_CUST
	if (!why && *entry == SOC_CUST_ADDR && share())
		why = "no flash tables for IPL_CUST";
#endif
	if (!why)
		why = optee_prepare(from ? from : &nor_store, dram_size, &optee);
	if (!why)
		*entry = handoff_install(*entry, optee);
	return why;
}

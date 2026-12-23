/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "soc_priv.h"

#if CFG_FAST_BOOT
#if CFG_FAST_BOOT == 3
#define DUAL		1
#undef CFG_FAST_BOOT
#define CFG_FAST_BOOT	1
#else
#define DUAL		0
#endif

#include "../infinity6c/fastboot.c"

#define STUB		0x20003000u
#define PSCI_CPU_ON	0x84000003

extern const uint8_t system_stub[], system_stub_end[];

static const struct store *boot_from;
static uint32_t dram_end;

struct stub_args {
	uint32_t call, core, core_entry, zero;
	uint32_t machine, tags, entry;
};

static struct stub_args stub;

/* a root file system in a uImage goes where its header says */
static void ramdisk_load(void)
{
	uint8_t *h = (uint8_t *)HEADER_ADDR;
	uint32_t to, len;
	struct extent e;

	if (find(boot_from, &e, "rootfs") || boot_from->read(&e, 0, HEADER_ADDR, UIMAGE_HDR) ||
	    get_be32(h) != UIMAGE_MAGIC || h[31] != COMP_NONE)
		return;
	len = get_be32(h + 12);
	to = get_be32(h + 16);
	if (!inside(to, len, dram_end - DRAM_BASE) || to < DRAM_BASE + 0x100000 ||
	    len > e.size - UIMAGE_HDR || boot_from->read(&e, UIMAGE_HDR, to, len) ||
	    xz_crc32((uint8_t *)to, len, 0) != get_be32(h + 24))
		print("rootfs has a bad image\r\n");
}

/* bootargs_rtos: rtos_master=N is the core for it, 1 if not given, 0 to have it start Linux */
static unsigned int rtos_core(void)
{
	static const char key[] = "rtos_master=";
	const char *s = env_get("bootargs_rtos");

	for (; s && *s; s++)
		if (!memcmp(s, key, sizeof(key) - 1))
			return s[sizeof(key) - 1] == '0' ? 0 : 1;
	return 1;
}

static void rtos_load(void)
{
	uint32_t entry;
	const char *why = load(boot_from, RTOS, dram_end - DRAM_BASE, &entry);

	if (why) {
		print("RTOS ");
		print(why);
		print("\r\n");
		return;
	}
	tags_write(entry - TAGS_BELOW, env_get("bootargs_rtos"));
	if (!rtos_core()) {
		stub.entry = entry;
		return;
	}
	stub.call = PSCI_CPU_ON;
	stub.core = rtos_core();
	stub.core_entry = entry;
}

void fast_start(const struct store *from, uint32_t dram_size)
{
	boot_from = from;
	dram_end = DRAM_BASE + dram_size;
	fast_boot(from, dram_size);
}

void __attribute__((noreturn)) jump_linux(uint32_t entry, uint32_t machine, uint32_t tags)
{
	uint32_t len = system_stub_end - system_stub;

	stub.machine = DUAL ? machine : 0;
	stub.tags = tags;
	stub.entry = entry;
	ramdisk_load();
	if (DUAL)
		rtos_load();
	memcpy((void *)STUB, system_stub, len);
	memcpy((void *)(STUB + len), &stub, sizeof(stub));
	system_start(boot_from, STUB);
}

#endif

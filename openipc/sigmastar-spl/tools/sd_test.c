/* SPDX-License-Identifier: GPL-2.0-or-later */
/* what sd_check.py runs: open the card, load a file */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "../xz/xz_config.h"

struct result {
	int init, find, read;
	uint32_t at, size;
};

__attribute__((section(".first"), used)) void test(struct result *r, const struct store *from,
						    const char *name, uint32_t to)
{
	struct extent e = { .name = name, .size = UBOOT_MAX };

	r->init = from->init();
	r->find = r->init ? -1 : from->find(&e, -1);
	r->at = e.at;
	r->size = e.size;
	r->read = r->find < 0 ? -1 : from->read(&e, 0, HEADER_ADDR, UIMAGE_HDR);
	if (r->size == UBOOT_MAX)
		r->size = e.size = UIMAGE_HDR + get_be32((uint8_t *)HEADER_ADDR + 12);
	if (!r->read)
		r->read = from->read(&e, 0, to, e.size);
}

void xz_crc32_init(void)
{
}

/* on its own in QEMU, as the guest's ELF file */
__attribute__((used)) void alone(void)
{
	extern const struct store sd_store;
	struct result r;
	uint32_t sum = 0, i;

	w16(REG(0x0030, 0x12), 0xFFFF);
	w16(REG(0x0030, 0x13), 0xFFFF);
	w16(REG(0x0030, 0x10), 1);
	test(&r, &sd_store, "UBOOT", 0x23A00000);
	for (i = 0; !r.read && i < r.size; i++)
		sum = (sum << 1 | sum >> 31) + r8(0x23A00000 + i);
	print("init ");
	print_hex(r.init, 8);
	print(" find ");
	print_hex(r.find, 8);
	print(" read ");
	print_hex(r.read, 8);
	print(" sum ");
	print_hex(sum, 8);
	print("\r\n");
	for (;;)
		;
}

__attribute__((naked, used)) void start(void)
{
	asm("ldr sp, =0x23380000\n\tb alone");
}

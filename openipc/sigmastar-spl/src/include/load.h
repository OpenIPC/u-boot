/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LOAD_H
#define LOAD_H

#include <stdint.h>
#include "soc.h"

#define HEADER_ADDR	0x23C0F000u
#ifndef UBOOT_MAX
#define UBOOT_MAX	0x200000
#endif
#define CUST_MAGIC	0x4E4C5049
#define CUST_PLAIN	0x434C5049
#define UIMAGE_HDR	64
#define AUTH_SIG	0x100

#ifndef SOC_AUTH_SIG
#define SOC_AUTH_SIG	AUTH_SIG
#endif
#ifndef SOC_CUST_SIG
#define SOC_CUST_SIG	SOC_AUTH_SIG
#endif
#ifndef SOC_CUST_ADDR
#define SOC_CUST_ADDR	0x23C00000u
#endif

/* one image on one boot device; at and size are in the device's own terms */
struct extent {
	const char *name;
	uint32_t at, size;
	uint8_t copy, backup;
};

struct store {
	const char *name;
	int (*init)(void);
	/* copy < 0 is the active one; 1 without a table to look in, -1 if missing */
	int (*find)(struct extent *e, int copy);
	int (*read)(const struct extent *e, uint32_t from, uint32_t to, uint32_t len);
	uint32_t uboot_at, cust_at;
};

extern const struct store nor_store, nand_store, uart_store;
extern const struct store sd_store, emmc_store, usb_store;

int parts_cis_find(int (*read)(uint32_t from, uint32_t to, uint32_t len),
		   struct extent *e, int copy);
/* the same for the older "MXPT" table */
int parts_mxp_find(int (*read)(uint32_t from, uint32_t to, uint32_t len),
		   struct extent *e, int copy);

#define HEAP_ADDR	0x23900000u
#define HEAP_SIZE	0x100000

void heap_reset(void);

int auth_wanted(void);
uint32_t auth_own_key(void);
uint32_t signed_len(uint32_t len);
/* for a uImage: some families do not sign its header, some decrypt */
int auth_uimage(uint32_t at, uint32_t len, uint32_t key);
const char *cust_signature(uint32_t at, uint32_t len);

const char *uboot_load(const struct store *from, const struct extent *e,
		       uint32_t dram_size, uint32_t *entry);
const char *cust_load(const struct store *from, const struct extent *e, uint32_t *entry);

#endif

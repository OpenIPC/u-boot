/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef IPL_H
#define IPL_H

#include <stdint.h>
#include "config.h"

#define TICKS_1US	12
#define TICKS_100US	1200
#define TICKS_250US	3000
#define TICKS_1MS	12000

#define DRAM_BASE	0x20000000u

#define ARRAY_SIZE(a)	(sizeof(a) / sizeof((a)[0]))

/* src/soc/<family>: clocks to trained DRAM; returns its size, halts if there is none */
struct store;

uint32_t soc_init(void);
/* after the memory test, before the boot devices */
void soc_before_load(void);
/* picks the boot device or devices and loads the next stage: 0, or why not */
const char *soc_load(uint32_t dram_size, uint32_t *entry);
void soc_nor_setup(void);
void soc_nor_clock(uint8_t mhz);
int soc_auth_fused(void);
/* serial loading: at 0 a transfer of n bytes begins, else byte n has come */
void soc_uart_progress(int at, uint32_t n);

const char *store_load(const struct store *from, uint32_t dram_size, uint32_t *entry);

uint32_t ticks(void);
void delay_ticks(uint32_t ticks);
int wait_bit(uint32_t reg, uint16_t bit, uint32_t limit);

void uart_init(void);
void uart_drain(void);
int uart_probe(void);
void uart_wait_tabs(void);
void putch(char c);
void print(const char *s);
void print_hex(uint32_t v, unsigned int digits);
void print_dec(uint32_t v);
/* kept for one line: after the memory test, or before a halt */
void dram_kind(const char *name);
void dram_mib(uint32_t size);
void dram_show(const char *verdict);
void banner(const char *strap, unsigned int value);

void __attribute__((noreturn)) halt(const char *why);
void report(const char *what, uint32_t failed);
void post(uint32_t code);
void times_init(void);
void stamp(uint32_t mark, const char *name);

int nor_init(void);
int nor_read(uint32_t from, uint32_t to, uint32_t len);
void miu_flush(void);

void gic_init(void);
void gic_cpu_init(void);
void mmu_on(uint32_t table);
void mmu_off(void);
void __attribute__((noreturn)) jump_arm(uint32_t entry);

int auth_check(uint32_t image, uint32_t len, uint32_t key);
int inflate(const uint8_t *in, uint32_t in_len, uint8_t *out, uint32_t out_max);
void otp_service(uint32_t op, uint32_t where, uint32_t v);

#endif

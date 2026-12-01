/******************************************************************************
*    Copyright (c) 2009-2012 by Hisi.
*    All rights reserved.
* ***
*    Create by Czyong. 2012-04-27
*
******************************************************************************/

#include <config.h>
#include "startup.h"
/* uart_early_puts() is uart.S's, reset_cpu() chip.c's */
extern void uart_early_puts(const char *ss);
extern void reset_cpu(unsigned long addr);
/******************************************************************************/
const unsigned int IMAGE_ENTRY = (TEXT_BASE + 0x100000);
/*
 * OpenIPC: the most U-Boot may take at IMAGE_ENTRY: U-Boot relocates itself
 * to the top of DRAM, and its image (about 400 KiB) is far below this.
 */
#define IMAGE_MAX_SIZE		(16 * 1024 * 1024)

typedef void (*ENTRY)(void);
/******************************************************************************/
#define error(_s)               uart_early_puts(_s)
#define putstr(_s)              uart_early_puts(_s)

#define large_malloc(_n)        malloc(_n)
#define large_free(_n)          free(_n)

/******************************************************************************/
/*
 * this value will be (_armboot_start - CONFIG_SYS_MALLOC_LEN)
 */
static char *malloc_start;

/******************************************************************************/
static void *malloc(unsigned int size)
{
	void *ptr = malloc_start;
	malloc_start += size;
	return ptr;
}
/******************************************************************************/
static void free(void *ptr)
{
}
/******************************************************************************/

#include "unlzma.c"

/******************************************************************************/
void start_armboot(void)
{
	ENTRY entry = (ENTRY)IMAGE_ENTRY;
	unsigned char *pdst = (unsigned char *)IMAGE_ENTRY;
	unsigned int image_data_len = input_data_end - input_data;

	malloc_start = (char *)(_armboot_start - CONFIG_SYS_MALLOC_LEN);

	/* DDR should larger than 16M */
	enable_mmu();

	dcache_enable(0);

	if (input_data[0] == 0x5D) {
		/* OpenIPC: a damaged image stops here, it is not run */
		if (decompress(input_data, image_data_len, pdst,
			       IMAGE_MAX_SIZE)) {
			uart_early_puts("Failed\r\n");
			for (;;)
				;
		}
	} else {
		int *s = (int *)input_data;
		int *d = (int *)pdst;
		unsigned int len = ((image_data_len + 3) >> 2);
		while (len--)
			*d++ = *s++;
	}
	/*
	 * No dcache_disable() here: clearing SCTLR.C before the clean leaves
	 * dirty lines that stop_mmu() would then write back over stack the CPU
	 * has since written uncached. stop_mmu() cleans and invalidates with
	 * the cache still on, then turns off the D-cache and MMU together.
	 */
	stop_mmu();

	entry();
}

/******************************************************************************/
void do_undefined_instruction(void)
{
	reset_cpu(0);
}

void do_software_interrupt(void)
{
	reset_cpu(0);
}

void do_prefetch_abort(void)
{
	reset_cpu(0);
}

void do_data_abort(void)
{
	reset_cpu(0);
}

void do_not_used(void)
{
	reset_cpu(0);
}

void do_fiq(void)
{
	reset_cpu(0);
}

void do_irq(void)
{
	reset_cpu(0);
}

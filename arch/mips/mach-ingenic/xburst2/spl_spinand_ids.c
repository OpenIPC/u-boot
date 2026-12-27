// SPDX-License-Identifier: GPL-2.0+
/* The shared SPI NAND table packed for the SPL: no names, spare or block count */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
#define ARRAY_SIZE(x)	(sizeof(x) / sizeof((x)[0]))

#include <openipc-spinand.h>

int main(void)
{
	const struct openipc_spinand *p = openipc_spinand_ids;
	int i;

	for (i = 0; i < ARRAY_SIZE(openipc_spinand_ids); i++, p++) {
		if ((p->page != 2048 && p->page != 4096) || p->id_len > 5 ||
		    p->planes < 1 || p->planes > 2) {
			fprintf(stderr, "%s does not fit the SPL's table\n",
				p->name);
			return 1;
		}
		printf("{ { 0x%02x, 0x%02x, 0x%02x, 0x%02x, 0x%02x }, %d, %d, %d, %d, %d, %d, %d, 0x%x },\n",
		       p->id[0], p->id[1], p->id[2], p->id[3], p->id[4],
		       p->id_len, p->nodummy, p->addr3, p->planes == 2,
		       p->page == 4096, p->ecc_shift, p->ecc_bits,
		       p->ecc_uncor);
	}
	return 0;
}

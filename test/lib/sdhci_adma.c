// SPDX-License-Identifier: GPL-2.0+
/*
 * Tests for SDHCI ADMA descriptor table sizing.
 */

#include <common.h>
#include <asm/cache.h>
#include <malloc.h>
#include <mmc.h>
#include <sdhci.h>
#include <test/lib.h>
#include <test/ut.h>

static int lib_test_sdhci_adma_boundary(struct unit_test_state *uts)
{
	const uint blocks = 65535;
	const uint total_len = blocks * MMC_MAX_BLOCK_LEN;
	const uint desc_count = DIV_ROUND_UP(total_len, ADMA_MAX_LEN);
	const uint alloc_size = ROUND(ADMA_TABLE_SZ, ARCH_DMA_MINALIGN);
	const uint flush_size = ROUND(desc_count * ADMA_DESC_LEN,
				      ARCH_DMA_MINALIGN);
	const dma_addr_t addr = 0x10000000;
	struct sdhci_adma_desc *table;
	struct mmc_data data = {
		.blocks = blocks,
		.blocksize = MMC_MAX_BLOCK_LEN,
	};
	uint i;

	ut_asserteq(CONFIG_SYS_MMC_MAX_BLK_COUNT, blocks);
	ut_asserteq(512, ADMA_TABLE_NO_ENTRIES);
	ut_asserteq(512, desc_count);
	ut_asserteq(alloc_size, flush_size);
	ut_asserteq(ADMA_DESC_LEN, sizeof(*table));

	table = sdhci_adma_init();
	ut_assertnonnull(table);
	sdhci_prepare_adma_table(table, &data, addr);

	for (i = 0; i < desc_count - 1; i++) {
		ut_asserteq(0, table[i].len);
		ut_assert(!(table[i].attr & ADMA_DESC_ATTR_END));
	}

	ut_asserteq(total_len - (desc_count - 1) * ADMA_MAX_LEN,
		    table[desc_count - 1].len);
	ut_asserteq(total_len, (desc_count - 1) * ADMA_MAX_LEN +
		    table[desc_count - 1].len);
	ut_asserteq(addr + (desc_count - 1) * ADMA_MAX_LEN,
		    table[desc_count - 1].addr_lo);
	ut_assert(table[desc_count - 1].attr & ADMA_DESC_ATTR_END);
	free(table);

	return 0;
}
LIB_TEST(lib_test_sdhci_adma_boundary, 0);

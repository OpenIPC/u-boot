/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"

int wait_bit(uint32_t reg, uint16_t bit, uint32_t limit)
{
	uint32_t start = ticks();

	while (!(r16(reg) & bit))
		if (ticks() - start > limit)
			return -1;
	return 0;
}

#ifndef SOC_NO_MIU_FLUSH
void miu_flush(void)
{
	w16(REG(L3BRIDGE, 0x05), 0);
	w16(REG(L3BRIDGE, 0x05), 1);
	if (wait_bit(REG(L3BRIDGE, 0x10), 0x1000, TICKS_1MS))
		print("MIU flush timed out\r\n");
}
#endif

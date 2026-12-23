/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

static unsigned int bits(uint32_t v, unsigned int hi, unsigned int lo)
{
	return v >> lo & ((1u << (hi - lo + 1)) - 1);
}

static void set(uint16_t bank, unsigned int n, unsigned int hi, unsigned int lo, uint16_t v)
{
	rmw16(REG(bank, n), ((1u << (hi - lo + 1)) - 1) << lo, v << lo);
}

static void usb_trim(uint16_t bank, unsigned int rterm, unsigned int current)
{
	set(bank, 0x14, 8, 5, rterm);
	set(bank, 0x17, 2, 0, current >> 1);
	set(bank, 0x16, 15, 15, current & 1);
}

static void eth_trim(uint32_t v)
{
	rmw16(REG(EMAC, 0x30), 0, 4);
	rmw16(REG(EMAC, 0x34), 0, 0x8000);
	set(EMAC, 0x42, 4, 0, bits(v, 4, 0));
	set(EMAC, 0x42, 12, 8, bits(v, 9, 5));
	set(EMAC, 0x30, 10, 7, bits(v, 13, 10));
	set(EMAC, 0x40, 3, 0, bits(v, 19, 16));
	rmw16(REG(0x0031, 0x2E), 0, 1);
}

static void hdmi_trim(uint32_t d, uint32_t e)
{
	set(0x1126, 0x38, 4, 0, bits(e, 20, 16));
	set(0x1126, 0x19, 4, 0, bits(e, 25, 21));
	set(0x1126, 0x19, 12, 8, bits(d, 4, 0));
	set(0x1126, 0x1A, 4, 0, bits(d, 12, 8));
	set(0x1126, 0x1A, 12, 8, bits(d, 20, 16));
}

void soc_analog_trim(void)
{
	uint32_t w2 = fuse(2), w3 = fuse(3), wd = fuse(13), we = fuse(14), wf = fuse(15);
	unsigned int i;

	if (bits(w2, 4, 4))
		usb_trim(0x1421, bits(w2, 3, 0), bits(we, 3, 0));
	if (bits(we, 12, 12))
		usb_trim(0x1425, bits(we, 7, 4), bits(we, 11, 8));
	if (bits(wd, 13, 13))
		usb_trim(0x1429, bits(wd, 8, 5), bits(wd, 12, 9));
	else if (bits(we, 12, 12))
		usb_trim(0x1429, bits(we, 7, 4), bits(we, 11, 8));
	if (bits(w2, 26, 26))
		set(PM_CLKGEN, 0x64, 6, 0, bits(w2, 15, 10) << 1 | 1);
	if (bits(w3, 20, 20))
		eth_trim(w3);
	if (bits(we, 15, 15)) {
		for (i = 0; i < 5; i++)
			set(0x1528, 0x45 + i, 1, 0, bits(w3, 15, 14));
		set(0x1528, 0x14, 12, 11, bits(we, 14, 13));
	}
	for (i = 0; i < 3; i++)
		if (bits(wf, 8 * i + 7, 8 * i + 7))
			set(0x1127, 0x1A + i, 6, 0, bits(wf, 8 * i + 6, 8 * i));
	if (bits(we, 26, 26))
		hdmi_trim(wd, we);
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define FSP(n)		REG(SOC_FSP, n)

#if CFG_NOR_QUAD

#define CMD_WRSR	0x01
#define CMD_RDSR	0x05
#define CMD_WREN	0x06
#define CMD_WRSR2	0x31
#define CMD_RDSR2	0x35
#define CMD_RDID	0x9F
#define MODE_QUAD	0x0A

static const struct {
	uint8_t maker, get, put, bit;
} quad[] = {
	{ 0xEF, CMD_RDSR2, CMD_WRSR2, 0x02 }, { 0xC8, CMD_RDSR2, CMD_WRSR2, 0x02 },
	{ 0xC2, CMD_RDSR, CMD_WRSR, 0x40 }, { 0x9D, CMD_RDSR, CMD_WRSR, 0x40 },
};

static int fsp(uint32_t tx, unsigned int sizes, unsigned int back, uint16_t ctrl)
{
	int ret;

	w16(FSP(0x60), tx);
	w16(FSP(0x61), tx >> 16);
	w16(FSP(0x6A), sizes);
	w16(FSP(0x6B), back);
	w16(FSP(0x6C), ctrl);
	w16(FSP(0x6D), 1);
	ret = wait_bit(FSP(0x6E), 1, 1000 * TICKS_1MS);
	w16(FSP(0x6F), 1);
	return ret ? -1 : r16(FSP(0x65));
}

static void quad_on(void)
{
	int maker = fsp(CMD_RDID, 1, 3, 7), sr;
	unsigned int i;

	if (maker < 0)
		return;
	for (i = 0; i < ARRAY_SIZE(quad); i++)
		if (quad[i].maker == (maker & 0xFF))
			break;
	if (i == ARRAY_SIZE(quad))
		return;
	sr = fsp(quad[i].get, 1, 1, 7);
	if (sr >= 0 && !(sr & quad[i].bit)) {
		fsp(CMD_WREN | quad[i].put << 8 | ((sr & 0xFF) | quad[i].bit) << 16 |
		    (uint32_t)CMD_RDSR << 24, 0x121, 0x100, 0xF007);
		sr = fsp(quad[i].get, 1, 1, 7);
	}
	if (sr < 0 || !(sr & quad[i].bit))
		return;
	w8(REG(SOC_QSPI, 0x72), MODE_QUAD);
	print("NOR on four wires\r\n");
}

#endif

int nor_setup(void)
{
#if CFG_NOR_QUAD
	quad_on();
#endif
	return 0;
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define FSP(n)		REG(SOC_FSP, n)
#define QSPI(n)		REG(SOC_QSPI, n)

#define FSP_TX		0x60
#define FSP_RX		0x65
#define FSP_RUN		0x0007
#define FSP_POLL	0xF007
#define FSP_LIMIT	(3000 * TICKS_1MS)

#define MODE_FAST	0x01
#define MODE_DUAL	0x02
#define MODE_QUAD	0x0A

#define CMD_WRSR	0x01
#define CMD_RDSR	0x05
#define CMD_WREN	0x06
#define CMD_WRSR2	0x31
#define CMD_RDSR2	0x35
#define CMD_RDID	0x9F

enum { QE_UNKNOWN, QE_SR1, QE_SR2, QE_SR1_SR2 };

/* where each maker keeps the bit that frees WP and HOLD for data */
static const struct {
	uint8_t maker, how, bit;
	uint16_t only;
} quad[] = {
	{ 0xEF, QE_SR1_SR2, 0x02, 0x4015 },
	{ 0xC8, QE_SR1_SR2, 0x02, 0x4015 },
	{ 0xEF, QE_SR2, 0x02, 0 },
	{ 0xC8, QE_SR2, 0x02, 0 },
	{ 0x0B, QE_SR1_SR2, 0x02, 0 },
	{ 0x5E, QE_SR2, 0x02, 0 },
	{ 0x68, QE_SR2, 0x02, 0 },
	{ 0x52, QE_SR2, 0x04, 0 },
	{ 0xC2, QE_SR1, 0x40, 0 },
	{ 0x9D, QE_SR1, 0x40, 0 },
	{ 0x1C, QE_SR1, 0x40, 0 },
	{ 0x20, QE_UNKNOWN, 0, 0x7015 },
	{ 0x20, QE_UNKNOWN, 0, 0x7016 },
	{ 0x20, QE_UNKNOWN, 0, 0x7017 },
	{ 0x20, QE_UNKNOWN, 0, 0x7018 },
	{ 0x20, QE_SR1, 0x40, 0 },
	{ 0x01, QE_UNKNOWN, 0, 0 },
	{ 0x1F, QE_UNKNOWN, 0, 0 },
	{ 0x37, QE_UNKNOWN, 0, 0 },
};

static int fsp_run(const uint8_t *tx, unsigned int n, uint16_t tx_sizes,
		   uint16_t rx_sizes, uint16_t ctrl)
{
	unsigned int i;
	int ret;

	for (i = 0; i < n; i += 2)
		w16(FSP(FSP_TX + i / 2), tx[i] | (i + 1 < n ? tx[i + 1] << 8 : 0));
	w16(FSP(0x6A), tx_sizes);
	w16(FSP(0x6B), rx_sizes);
	w16(FSP(0x6C), ctrl);
	w16(FSP(0x6D), 1);
	ret = wait_bit(FSP(0x6E), 1, FSP_LIMIT);
	w16(FSP(0x6F), 1);
	if (ret)
		print("FSP timed out\r\n");
	return ret;
}

static int query(uint8_t cmd, uint8_t *to, unsigned int n)
{
	unsigned int i;

	if (fsp_run(&cmd, 1, 1, n, FSP_RUN))
		return -1;
	for (i = 0; i < n; i++)
		to[i] = r16(FSP(FSP_RX + i / 2)) >> (i & 1 ? 8 : 0);
	return 0;
}

static int status_write(uint8_t cmd, uint8_t a, int b)
{
	uint8_t tx[5] = { CMD_WREN, cmd, a };
	unsigned int n = 3;

	if (b >= 0)
		tx[n++] = b;
	tx[n++] = CMD_RDSR;
	return fsp_run(tx, n, 0x101 | (n - 2) << 4, 0x100, FSP_POLL);
}

static int quad_bit(unsigned int how, uint8_t bit)
{
	uint8_t sr, sr2, get = how == QE_SR1 ? CMD_RDSR : CMD_RDSR2;
	int ret;

	if (query(CMD_RDSR, &sr, 1) || query(get, &sr2, 1))
		return -1;
	if (sr2 & bit)
		return 0;
	sr &= 0xFC;
	if (how == QE_SR1)
		ret = status_write(CMD_WRSR, sr | bit, -1);
	else if (how == QE_SR2)
		ret = status_write(CMD_WRSR2, sr2 | bit, -1);
	else
		ret = status_write(CMD_WRSR, sr, sr2 | bit);
	if (ret || query(get, &sr2, 1))
		return -1;
	return sr2 & bit ? 0 : -1;
}

static uint8_t read_mode(const uint8_t *id)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(quad); i++)
		if (quad[i].maker == id[0] &&
		    (!quad[i].only || quad[i].only == (id[1] << 8 | id[2])))
			break;
	if (i == ARRAY_SIZE(quad))
		return MODE_FAST;
	if (quad[i].how == QE_UNKNOWN || quad_bit(quad[i].how, quad[i].bit) ||
	    !CFG_NOR_QUAD || board_find(r8(REG(CHIPTOP, 0x48)))->line == LINE_XM)
		return MODE_DUAL;
	return MODE_QUAD;
}

int nor_setup(void)
{
	uint8_t id[3], mode;

	w8(QSPI(0x72), MODE_FAST);
	if (query(CMD_RDID, id, sizeof(id)))
		return -1;
	print("NOR ");
	print_hex(id[0] << 16 | id[1] << 8 | id[2], 6);
	if (!id[0] || id[0] == 0xFF) {
		print("\r\n");
		return -1;
	}
	mode = read_mode(id);
	w8(QSPI(0x72), mode);
	print(mode == MODE_QUAD ? ", quad reads\r\n" :
	      mode == MODE_DUAL ? ", dual reads\r\n" : ", unknown, fast reads\r\n");
	return 0;
}

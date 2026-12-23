/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "regs.h"
#include "soc_priv.h"

#define FSP(n)		REG(SOC_FSP, n)
#define FSP_ONE		0x0007
#define FSP_WRITE_STATUS 0xF007
#define FSP_LIMIT	(3000 * TICKS_1MS)
#define QSPI_MODE	REG(SOC_QSPI, 0x72)
#define QSPI_QUAD_IO	10

#define CHIP_ID		REG(PM_TOP, 0x00)
#define CHIP_REV	(REG(PM_TOP, 0x01) + 1)
#define CHIP_M6		0xF4

/* the first revision's BDMA does not read the flash */
int nor_has_dma(void)
{
	return r8(CHIP_ID) != CHIP_M6 || r8(CHIP_REV) & 1;
}

#if CFG_NOR_QUAD
static int fsp_run(uint16_t cmd, uint16_t more, uint16_t send, uint16_t receive,
		   uint16_t ctrl)
{
	int ret;

	w8(QSPI_MODE, 1);
	w16(FSP(0x60), cmd);
	w16(FSP(0x61), more);
	w16(FSP(0x6A), send);
	w16(FSP(0x6B), receive);
	w16(FSP(0x6C), ctrl);
	w16(FSP(0x6D), 1);
	ret = wait_bit(FSP(0x6E), 1, FSP_LIMIT);
	w16(FSP(0x6F), 1);
	return ret;
}

static void quad_enable(void)
{
	uint8_t status;

	if (fsp_run(0x9F, 0, 1, 3, FSP_ONE) || r16(FSP(0x65)) != 0x40EF ||
	    r8(FSP(0x66)) != 0x18)
		return;
	soc_nand_clock(104);
	if (fsp_run(0x35, 0, 1, 1, FSP_ONE))
		return;
	status = r8(FSP(0x65));
	if (!(status & 2))
		fsp_run(0x3106, 0x0500 | status | 2, 0x0121, 0x0100, FSP_WRITE_STATUS);
	w8(QSPI_MODE, QSPI_QUAD_IO);
	print("W25Q128 at 104 MHz, 4 lines\r\n");
}
#endif

int nor_setup(void)
{
#if CFG_NOR_QUAD
	quad_enable();
#endif
	return 0;
}

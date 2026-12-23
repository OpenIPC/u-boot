/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef DDR_H
#define DDR_H

#include <stdint.h>
#include "soc_priv.h"

/* first register of a run, its length, then the values; a length of 0 is an operation */
#define AT(bank, reg, n)	(BANK_##bank << 11 | (reg) << 4 | (n))
#define OP(op, arg)		((op) << 11 | (arg) << 4)
#define END			OP(OP_END, 0)
#define WAIT_US(us)		OP(OP_WAIT, 0), (us)
#define RUN(list)		OP(OP_RUN, RUN_##list)
#define BOARD_WR		OP(OP_BOARD, 0)
#define BOARD_RD		OP(OP_BOARD, 1)
#define BOARD_DRIVE		OP(OP_BOARD, 2)
#define BYTE(bank, reg, v)	OP(OP_BYTE, 0), AT(bank, reg, 1), (v)
#define SET(bank, reg, v)	OP(OP_SET, 0), AT(bank, reg, 1), (v)

/* what only a cold start does, only a resume, or both differently; with the comma behind it */
#define COUNT(...)		(sizeof((const uint16_t[]){ __VA_ARGS__ }) / 2)
#if CFG_RESUME
#define COLD(...)		OP(OP_COLD, COUNT(__VA_ARGS__)), __VA_ARGS__,
#define WARM(...)		OP(OP_WARM, COUNT(__VA_ARGS__)), __VA_ARGS__,
#else
#define COLD(...)		__VA_ARGS__,
#define WARM(...)
#endif

enum { OP_END, OP_WAIT, OP_RUN, OP_BOARD, OP_BYTE, OP_SET, OP_COLD, OP_WARM };
enum { RUN_QUIET, RUN_DLL, RUN_POST_DLL, RUN_UNMASK, RUN_MASTERS };

enum {
	BANK_0x1010, BANK_0x1011, BANK_0x1012, BANK_0x1013,
	BANK_0x1608, BANK_0x1610, BANK_0x1611, BANK_0x1613, BANK_0x1614,
	BANK_0x1642, BANK_0x1647, BANK_0x1648, BANK_0x1649, BANK_0x164A, BANK_0x164B,
	BANK_0x1650, BANK_0x1651, BANK_0x1652, BANK_0x1658,
};

struct ddr_board {
	uint16_t wr[9], rd[9], drive;
};

struct ddr_kind {
	const char *name;
	const uint16_t *stream;
	const struct ddr_board *board;
};

const struct ddr_kind *ddr_kind(unsigned int bond);

/* the memory test engine at once: 0, or why not */
int ddr_fill(uint32_t at, uint32_t len);

#endif

// SPDX-License-Identifier: GPL-2.0+
/*
 * SD card on SDIO0, the FCIE5 SD host of the SigmaStar SoCs.
 *
 * One job runs a command and, with DTRX_EN, its data: the command goes in
 * through the CMD/RSP FIFO (byte 0 = 0x40 | index, then the argument most
 * significant byte first), the response comes back in the same FIFO, and
 * data moves between the card and DDR by DMA (MIU addresses) in blocks of
 * BLK_SIZE. MIE_EVENT reports the command's and the data's end, SD_STS
 * the errors. A write sends the command first, then runs the data alone
 * with JOB_DIR set.
 *
 * After the vendor U-Boot 2015.01 (drivers/mstar/sdmmc: hal_sdmmc_v5.c,
 * hal_card_platform_<die>.c and ms_sdmmc_ub.c, which drives U-Boot's mmc
 * core the same way): the SDIO0 IP on the SD pads, DMA, bypass timing.
 * The host is the same on every die; its bank, clock, pad mux, card power
 * and card detect are not, and are under "Platform" below.
 */

#include <common.h>
#include <log.h>
#include <mmc.h>
#include <part.h>
#include <time.h>
#include <wait_bit.h>
#include <asm/io.h>
#include <asm/arch/sigmastar.h>
#include <linux/delay.h>

#define SD_REG(r)		SS_REG(SS_BANK_SDIO0, r)
#define SD_MIE_EVENT		SD_REG(0x00)
#define SD_MMA_PRI		SD_REG(0x02)
#define SD_DMA_ADDR_L		SD_REG(0x03)
#define SD_DMA_ADDR_H		SD_REG(0x04)
#define SD_DMA_ADDR_MSB		SD_REG(0x19)
#define SD_DMA_LEN_L		SD_REG(0x05)
#define SD_DMA_LEN_H		SD_REG(0x06)
#define SD_MIE_FUNC_CTL		SD_REG(0x07)
#define SD_JOB_BLK_CNT		SD_REG(0x08)
#define SD_BLK_SIZE		SD_REG(0x09)
#define SD_CMD_RSP_SIZE		SD_REG(0x0A)
#define SD_MODE			SD_REG(0x0B)
#define SD_CTL			SD_REG(0x0C)
#define SD_STS			SD_REG(0x0D)
#define SD_BOOT_MOD		SD_REG(0x0E)
#define SD_DDR_MOD		SD_REG(0x0F)
#define SD_FIFO(i)		SD_REG(0x20 + (i) / 2)	/* CMD/RSP bytes */
#define SD_BOOT			SD_REG(0x37)
#define SD_FCIE_RST		SD_REG(0x3F)

/* MIE_EVENT */
#define EV_DATA_END		BIT(0)
#define EV_CMD_END		BIT(1)
#define EV_ERR_STS		BIT(2)
#define EV_BUSY_END		BIT(4)
#define EV_R2N_RDY		BIT(5)
#define EV_ALL			(EV_DATA_END | EV_CMD_END | EV_ERR_STS | \
				 EV_BUSY_END | EV_R2N_RDY)
/* MMA_PRI */
#define MMA_PRI_RW		(BIT(0) | BIT(1))
/* MIE_FUNC_CTL */
#define FUNC_SDIO_MODE		BIT(2)
/* SD_MODE */
#define MODE_CLK_EN		BIT(0)
#define MODE_BUS_4		BIT(1)
#define MODE_DMA_RD_CLK_STOP	BIT(7)
/* SD_CTL */
#define CTL_RSPR2_EN		BIT(0)
#define CTL_RSP_EN		BIT(1)
#define CTL_CMD_EN		BIT(2)
#define CTL_DTRX_EN		BIT(3)
#define CTL_JOB_DIR		BIT(4)	/* to the card */
#define CTL_JOB_START		BIT(6)
#define CTL_ERR_DET_ON		BIT(9)
/* SD_STS */
#define STS_RD_CERR		BIT(0)
#define STS_WR_CERR		BIT(1)
#define STS_WR_TOUT		BIT(2)
#define STS_CMD_NORSP		BIT(3)
#define STS_CMDRSP_CERR		BIT(4)
#define STS_RD_TOUT		BIT(5)
#define STS_DAT0		BIT(8)
#define STS_ERRS		0x3f
#define STS_TOUTS		(STS_WR_TOUT | STS_CMD_NORSP | STS_RD_TOUT)
/* CMD_RSP_SIZE: the command is 5 bytes */
#define CMD_SIZE		(5 << 8)
/* BOOT_MOD, BOOT */
#define BOOT_MOD_BOOT		BIT(2)
#define BOOT_NAND_SRAM_IMI	(BIT(0) | BIT(1) | BIT(2))
/* FCIE_RST */
#define RST_SOFT		BIT(0)
#define RST_STS			(BIT(1) | BIT(2) | BIT(3))

/*
 * DDR_MOD at every speed up to HS: bypass timing on infinity3; the later
 * vendor trees have left bypass mode, without the falling-edge latch on
 * infinity6c
 */
#define DDR_PAD_CLK_SEL		BIT(10)
#define DDR_PAD_IN_SEL		BIT(13)
#define DDR_FALL_LATCH		BIT(14)
#if defined(CONFIG_SS_INFINITY3)
#define SD_DDR_MOD_TIMING	0
#elif defined(CONFIG_SS_I6C_FAMILY) || defined(CONFIG_SS_IFADO)
#define SD_DDR_MOD_TIMING	(DDR_PAD_CLK_SEL | DDR_PAD_IN_SEL)
#else
#define SD_DDR_MOD_TIMING	(DDR_PAD_CLK_SEL | DDR_PAD_IN_SEL | DDR_FALL_LATCH)
#endif

/* Platform: clock, pads, card power and card detect */
#define PAD_OEN			BIT(5)	/* set: input, the pad to the IP */
#define PAD_OUT			BIT(4)
#define CHIPTOP_ALLPAD		SS_REG(SS_BANK_CHIPTOP, 0x50)
#define CHIPTOP_ALLPAD_IN	BIT(15)
#define CHIPTOP_SD_MODE		SS_REG(SS_BANK_CHIPTOP, 0x08)
#define CHIPTOP_SD_PULL_DRV	SS_REG(SS_BANK_CHIPTOP, 0x32)
#define CHIPTOP_SD_PULL		(0x1f << 8)	/* D3-D0, CMD pull-ups */
#define CHIPTOP_SD_DRV		0x3f		/* CLK, D3-D0, CMD drive */
#define CHIPTOP_FUART_MODE	SS_REG(SS_BANK_CHIPTOP, 0x03)
#define PADTOP_SD_POWER		SS_REG(SS_BANK_PADTOP, 0x17)
#define PADTOP_SD_PAD(i)	SS_REG(SS_BANK_PADTOP, 0x50 + (i)) /* CLK, CMD, D0-D3 */
#define PADTOP(r)		SS_REG(SS_BANK_PADTOP, r)
#define PADGPIO(r)		SS_REG(SS_BANK_PADGPIO, r)
#define PM_SD_CDZ_MODE		SS_REG(SS_BANK_PMSLEEP, 0x28)
#define PM_SD_CDZ_EN		BIT(14)
#define PM_GPIO_SD_CDZ		SS_REG(SS_BANK_PMGPIO, 0x47)
#define CDZ_OEN			BIT(0)
#define CDZ_IN			BIT(2)	/* low: a card is in */
/* SCGPCTRL reg 0x25: the SD clock leaves the boot clock */
#ifdef CONFIG_SS_IFORD
#define SCGP_SD_CLK		SS_REG(SS_BANK_SCGPCTRL_SD, 0x25)
#else
#define SCGP_SD_CLK		SS_REG(SS_BANK_SCGPCTRL, 0x25)
#endif

/*
 * SD_CLKGEN: [4:2] or [5:2] select, [1] invert, [0] gate, and on the
 * infinity6 dies a "boot" select above them that stays set
 */
#if defined(CONFIG_SS_INFINITY3)
#define SD_CLKGEN		SS_REG(SS_BANK_CLKGEN0, 0x45)
#define SD_CLKGEN_MASK		0x3f
#define SD_CLKGEN_BOOT		0
#elif defined(CONFIG_SS_INFINITY2M)
#define SD_CLKGEN		SS_REG(SS_BANK_CLKGEN0, 0x45)
#define SD_CLKGEN_MASK		0x3f
#define SD_CLKGEN_BOOT		0
#define SCGP_SD_BOOTCLK		BIT(3)
#elif defined(CONFIG_SS_IFORD_FAMILY)
/*
 * Iford's and Ifliegen's hal_card_platform.c: bit 7 set once at init;
 * each clock change clears the gate and the select and sets bit 6, the
 * glitch-free select, again
 */
#define SD_CLKGEN		SS_REG(SS_BANK_CLKGEN0, 0x43)
#define SD_CLKGEN_MASK		0x7f
#define SD_CLKGEN_BOOT		BIT(6)
#define SD_CLKGEN_ON		BIT(7)
#define SCGP_SD_BOOTCLK		BIT(7)
#elif defined(CONFIG_SS_I6C_FAMILY) || defined(CONFIG_SS_MERCURY6) || \
      defined(CONFIG_SS_IFADO)
#define SD_CLKGEN		SS_REG(SS_BANK_CLKGEN0, 0x43)
#define SD_CLKGEN_MASK		0x7f
#define SD_CLKGEN_BOOT		BIT(6)
#define SCGP_SD_BOOTCLK		BIT(7)
#else
#define SD_CLKGEN		SS_REG(SS_BANK_CLKGEN0, 0x43)
#define SD_CLKGEN_MASK		0x3f
#define SD_CLKGEN_BOOT		BIT(5)
#define SCGP_SD_BOOTCLK		BIT(7)
#endif

#ifdef CONFIG_SS_IFADO
#define SD_CTL_CMD		(CTL_CMD_EN | CTL_ERR_DET_ON)
#define SD_CLK_STOP(cmd, data)	((cmd)->cmdidx == MMC_CMD_READ_MULTIPLE_BLOCK)
#else
#define SD_CTL_CMD		CTL_CMD_EN
#define SD_CLK_STOP(cmd, data)	(data)
#endif

#define WT_RESET_MS		100
#define WT_RSP_MS		10
#define WT_READ_MS		2000
#define WT_WRITE_MS		3000
#define WT_DAT0_MS		1000
#define WT_POWEROFF_MS		(IS_ENABLED(CONFIG_SS_IFADO) ? 50 : 25)
#define WT_POWERUP_MS		20
#define WT_POWERON_MS		60

#define SD_MAX_BLOCKS		1024

/* CLKGEN selects 0-7: what the SDIO0 clock runs at */
static const u32 sd_clocks[] = {
	48000000, 43200000, 40000000, 36000000,
	32000000, 20000000, 12000000, 300000,
};

static u16 sd_bus_width;
static unsigned int sd_nrc_us = 100;

static void sd_reset(void)
{
	clrbits_le16(SD_CTL, CTL_JOB_START);
	clrbits_le16(SD_FCIE_RST, RST_SOFT);
	if (wait_for_bit_le16((void *)SD_FCIE_RST, RST_STS, true, WT_RESET_MS,
			      false))
		printf("SD: IP reset low failed\n");
	setbits_le16(SD_FCIE_RST, RST_SOFT);
	if (wait_for_bit_le16((void *)SD_FCIE_RST, RST_STS, false, WT_RESET_MS,
			      false))
		printf("SD: IP reset high failed\n");
}

/* All of the events, or -ETIMEDOUT */
static int sd_wait_event(u16 events, unsigned int ms)
{
	return wait_for_bit_le16((void *)SD_MIE_EVENT, events, true, ms,
				 false);
}

static u8 sd_fifo_byte(unsigned int i)
{
	return readw(SD_FIFO(i)) >> (i & 1 ? 8 : 0);
}

static u32 sd_rsp_word(unsigned int first)
{
	return sd_fifo_byte(first) << 24 | sd_fifo_byte(first + 1) << 16 |
	       sd_fifo_byte(first + 2) << 8 | sd_fifo_byte(first + 3);
}

/* Response size and SD_CTL bits for a response type */
static void sd_rsp_setting(uint resp_type, u16 *size, u16 *ctl)
{
	if (!(resp_type & MMC_RSP_PRESENT)) {
		*size = 0;
		*ctl = 0;
	} else if (resp_type & MMC_RSP_136) {
		*size = 0x10;
		*ctl = CTL_RSPR2_EN | CTL_RSP_EN;
	} else {
		*size = 5;
		*ctl = CTL_RSP_EN;
	}
}

static int sd_status_err(uint resp_type)
{
	u16 sts = readw(SD_STS) & STS_ERRS;

	/* R3 carries no CRC; the IP flags one anyway */
	if (!(resp_type & MMC_RSP_CRC))
		sts &= ~STS_CMDRSP_CERR;
	if (sts & STS_TOUTS)
		return -ETIMEDOUT;
	return sts ? -EIO : 0;
}

/* SD_STS and MIE_EVENT clear before a job starts */
static void sd_clear_status(void)
{
	writew(STS_ERRS, SD_STS);
	writew(EV_ALL, SD_MIE_EVENT);
}

static void sd_setup_job(struct mmc_cmd *cmd, struct mmc_data *data)
{
	u16 rsp_size, rsp_ctl;
	ulong addr;
	u32 len;

	sd_rsp_setting(cmd->resp_type, &rsp_size, &rsp_ctl);

	writew((cmd->cmdarg >> 24 & 0xff) << 8 | (0x40 | cmd->cmdidx),
	       SD_FIFO(0));
	writew((cmd->cmdarg >> 8 & 0xff) << 8 | (cmd->cmdarg >> 16 & 0xff),
	       SD_FIFO(2));
	writew(cmd->cmdarg & 0xff, SD_FIFO(4));

	if (data) {
		addr = data->flags & MMC_DATA_READ ? (ulong)data->dest :
						     (ulong)data->src;
		len = data->blocks * data->blocksize;
		if (data->flags & MMC_DATA_WRITE)
			ss_miu_flush();
		writew(data->blocksize, SD_BLK_SIZE);
		writew(data->blocks, SD_JOB_BLK_CNT);
		writew(len & 0xffff, SD_DMA_LEN_L);
		writew(len >> 16, SD_DMA_LEN_H);
		writew(SS_MIU_ADDR(addr) & 0xffff, SD_DMA_ADDR_L);
		writew(SS_MIU_ADDR(addr) >> 16, SD_DMA_ADDR_H);
#ifdef CONFIG_SS_IFADO
		writew(0, SD_DMA_ADDR_MSB);
#endif
	}

	writew(CMD_SIZE | rsp_size, SD_CMD_RSP_SIZE);
	writew(FUNC_SDIO_MODE, SD_MIE_FUNC_CTL);
	writew(MODE_CLK_EN | sd_bus_width |
	       (SD_CLK_STOP(cmd, data) ? MODE_DMA_RD_CLK_STOP : 0), SD_MODE);
	writew(rsp_ctl | (data && data->flags & MMC_DATA_WRITE ?
			  CTL_JOB_DIR : 0), SD_CTL);
	writew(MMA_PRI_RW, SD_MMA_PRI);
	writew(SD_DDR_MOD_TIMING, SD_DDR_MOD);
	clrbits_le16(SD_BOOT_MOD, BOOT_MOD_BOOT);
	clrbits_le16(SD_BOOT, BOOT_NAND_SRAM_IMI);
	udelay(sd_nrc_us);
	sd_clear_status();
}

/* A write's data, after its command: the job again, data alone */
static int sd_write_data(void)
{
	sd_clear_status();
	writew(CTL_JOB_DIR, SD_CTL);
	setbits_le16(SD_CTL, CTL_DTRX_EN | CTL_JOB_START);
	return sd_wait_event(EV_DATA_END, WT_WRITE_MS);
}

static int ms_sd_send_cmd(struct mmc *mmc, struct mmc_cmd *cmd,
			  struct mmc_data *data)
{
	bool read = data && data->flags & MMC_DATA_READ;
	int ret;

	sd_setup_job(cmd, data);
	if (read) {
		setbits_le16(SD_CTL, SD_CTL_CMD | CTL_DTRX_EN | CTL_JOB_START);
		ret = sd_wait_event(EV_CMD_END | EV_DATA_END,
				    WT_RSP_MS + WT_READ_MS);
	} else {
		setbits_le16(SD_CTL, SD_CTL_CMD | CTL_JOB_START);
		ret = sd_wait_event(EV_CMD_END, WT_RSP_MS);
	}
	if (ret) {
		/* No end event: the IP is stuck, as the vendor resets it */
		ret = sd_status_err(cmd->resp_type) ?: -ETIMEDOUT;
		sd_reset();
		return ret;
	}

	if ((cmd->resp_type & MMC_RSP_BUSY) &&
	    wait_for_bit_le16((void *)SD_STS, STS_DAT0, true, WT_DAT0_MS,
			      false)) {
		sd_reset();
		return -ETIMEDOUT;
	}

	ret = sd_status_err(cmd->resp_type);
	if (!ret && data && !read && sd_write_data()) {
		sd_reset();
		return -ETIMEDOUT;
	}
	if (!ret)
		ret = sd_status_err(cmd->resp_type);

	/* Byte 0 is the command index (0x3F for R2); the CRC is not kept */
	cmd->response[0] = sd_rsp_word(1);
	if (cmd->resp_type & MMC_RSP_136) {
		cmd->response[1] = sd_rsp_word(5);
		cmd->response[2] = sd_rsp_word(9);
		cmd->response[3] = sd_rsp_word(13) & ~0xff;
	}
	return ret;
}

/* The vendor's Nrc wait before a command, for the clock it runs at */
static unsigned int sd_nrc_for(u32 hz)
{
	if (hz >= 8000000)
		return 1;
	if (hz >= 4000000)
		return 2;
	if (hz >= 2000000)
		return 4;
	if (hz >= 1000000)
		return 8;
	if (hz >= 400000)
		return 20;
	return 27;
}

static int ms_sd_set_ios(struct mmc *mmc)
{
	unsigned int sel;

	if (mmc->clock) {
		/* The fastest clock not above the one asked for */
		for (sel = 0; sel < ARRAY_SIZE(sd_clocks) - 1; sel++)
			if (sd_clocks[sel] <= mmc->clock)
				break;
		clrsetbits_le16(SD_CLKGEN, SD_CLKGEN_MASK,
				SD_CLKGEN_BOOT | sel << 2);
		sd_nrc_us = sd_nrc_for(sd_clocks[sel]);
	}
	sd_bus_width = mmc->bus_width == 4 ? MODE_BUS_4 : 0;
	return 0;
}

#if defined(CONFIG_SS_INFINITY6E)

/* The SD pads' GPIO registers, PADTOP: D1, D0, CLK, CMD, D3, D2 */
#define SD6E_PAD_FIRST		0x12
#define SD6E_PAD_LAST		0x17
#define SD6E_PAD_CLK		0x14
#define SD6E_PULL		BIT(4)
#define SD6E_OEN		BIT(2)
#define SD6E_OUT		BIT(1)
#define SD6E_DRV		BIT(7)
#define SD6E_CDZ		0x11
#define SD6E_CDZ_IN		BIT(0)
#define SD6E_POWER_A		0x25
#define SD6E_POWER_B		0x10
#define SD6E_MODE		0x67
#define SD6E_MODE_MASK		(BIT(13) | BIT(12) | BIT(9) | BIT(8))
#define SD6E_MODE_SD		(BIT(9) | BIT(8))
#define SD6E_MODE2		0x68
#define SD6E_SPI1_MODE		(BIT(2) | BIT(1) | BIT(0))
#define SD6E_FUART_MODE		0x6E

static int sd_card_in(void)
{
	setbits_le16(PADTOP(SD6E_CDZ), SD6E_OEN);
	return !(readw(PADTOP(SD6E_CDZ)) & SD6E_CDZ_IN);
}

static void sd_plat_init(void)
{
	unsigned int r;

	setbits_le16(SCGP_SD_CLK, SCGP_SD_BOOTCLK);
	clrsetbits_le16(SD_CLKGEN, SD_CLKGEN_MASK, SD_CLKGEN_BOOT);
	clrsetbits_le16(PADTOP(SD6E_MODE), SD6E_MODE_MASK, SD6E_MODE_SD);
	clrbits_le16(PADTOP(SD6E_MODE2), BIT(9));
	/* reg_spi1_mode 3 takes these pads */
	if ((readw(PADTOP(SD6E_MODE2)) & 7) == 3)
		clrbits_le16(PADTOP(SD6E_MODE2), SD6E_SPI1_MODE);
	for (r = SD6E_PAD_FIRST; r <= SD6E_PAD_LAST; r++) {
		if (r != SD6E_PAD_CLK)
			setbits_le16(PADTOP(r), SD6E_PULL);
		clrbits_le16(PADTOP(r), SD6E_DRV);
	}
}

static void sd_pads(bool on)
{
	unsigned int r;

	for (r = SD6E_PAD_FIRST; r <= SD6E_PAD_LAST; r++) {
		if (r != SD6E_PAD_CLK) {
			if (on)
				setbits_le16(PADTOP(r), SD6E_PULL);
			else
				clrbits_le16(PADTOP(r), SD6E_PULL);
		}
		if (on)
			setbits_le16(PADTOP(r), SD6E_OEN);
		else
			clrbits_le16(PADTOP(r), SD6E_OEN | SD6E_OUT);
	}
	clrbits_le16(PADTOP(SD6E_MODE), SD6E_MODE_MASK);
	clrbits_le16(PADTOP(SD6E_MODE2), BIT(9) | BIT(8));
	if (on)
		setbits_le16(PADTOP(SD6E_MODE), SD6E_MODE_SD);
}

/* Card power, low active: on the fuart pad on some boards, sd0 on others */
static void sd_power(bool on, unsigned int ms)
{
	static const u8 regs[] = { SD6E_POWER_A, SD6E_POWER_B };
	unsigned int i;

	/* reg_fuart_mode 1 takes the power pad */
	if (on && (readw(PADTOP(SD6E_FUART_MODE)) & 0x70) == 0x10)
		setbits_le16(PADTOP(SD6E_FUART_MODE), BIT(6));
	for (i = 0; i < ARRAY_SIZE(regs); i++) {
		clrbits_le16(PADTOP(regs[i]), SD6E_OEN);
		if (on)
			clrbits_le16(PADTOP(regs[i]), SD6E_OUT);
		else
			setbits_le16(PADTOP(regs[i]), SD6E_OUT);
	}
	mdelay(ms);
}

#elif defined(CONFIG_SS_IFLIEGEN)

/*
 * Ifliegen's SD0 (mmc_host/src/ifliegen, IP_SD and PAD_SD_MD1, the
 * board's mmc0): PADGPIO CLK at 0x0F, CMD, D0-D3 from 0x10, card detect
 * at 0x16 (PAD_PM_SD_CDZ), the mode in PADTOP 0x61 (its cdz-pad given:
 * SD and CDZ mode, bits 0 and 4), the card powered from PAD_FUART_RTS,
 * PADGPIO 0x34, low active. SC_GP_CTRL is bank 0x1133 here.
 */
#define SDLG_PAD_CLK		0x0F
#define SDLG_PAD_FIRST		0x10	/* CMD, D0, D1, D2, D3 */
#define SDLG_PAD_LAST		0x14
#define SDLG_PULL		BIT(4)
#define SDLG_DRV		BIT(7)
#define SDLG_CDZ		0x16
#define SDLG_CDZ_IN		BIT(0)
#define SDLG_CDZ_OEN		BIT(2)
#define SDLG_MODE		0x61
#define SDLG_MODE_MASK		(BIT(12) | BIT(9) | BIT(8) | BIT(4) | BIT(0))
#define SDLG_MODE_SD		BIT(0)
#define SDLG_MODE_CDZ		BIT(4)
#define SDLG_POWER		0x34
#define SDLG_POWER_GPIO		BIT(3)
#define SDLG_POWER_OEN		BIT(2)
#define SDLG_POWER_OUT		BIT(1)
#define SD_CLK_EN_REG		SD_REG(0x3E)
#define SD_MCG_OFF		BIT(14)

static int sd_card_in(void)
{
	setbits_le16(PADGPIO(SDLG_CDZ), SDLG_CDZ_OEN);
	return !(readw(PADGPIO(SDLG_CDZ)) & SDLG_CDZ_IN);
}

static void sd_plat_init(void)
{
	unsigned int r;

	setbits_le16(SD_CLK_EN_REG, SD_MCG_OFF);
	/* The SD clock off the 12 MHz boot clock */
	setbits_le16(SCGP_SD_CLK, SCGP_SD_BOOTCLK);
	clrsetbits_le16(SD_CLKGEN, 0xff, SD_CLKGEN_ON);
	setbits_le16(PADGPIO(SDLG_CDZ), BIT(5) | BIT(4));
	setbits_le16(PADGPIO(SDLG_PAD_CLK), SDLG_DRV);
	for (r = SDLG_PAD_FIRST; r <= SDLG_PAD_LAST; r++)
		setbits_le16(PADGPIO(r), SDLG_PULL | SDLG_DRV);
}

static void sd_pads(bool on)
{
	clrsetbits_le16(PADTOP(SDLG_MODE), SDLG_MODE_MASK,
			SDLG_MODE_CDZ | (on ? SDLG_MODE_SD : 0));
}

/* Card power, low active */
static void sd_power(bool on, unsigned int ms)
{
	setbits_le16(PADGPIO(SDLG_POWER), SDLG_POWER_GPIO);
	clrbits_le16(PADGPIO(SDLG_POWER), SDLG_POWER_OEN);
	if (on)
		clrbits_le16(PADGPIO(SDLG_POWER), SDLG_POWER_OUT);
	else
		setbits_le16(PADGPIO(SDLG_POWER), SDLG_POWER_OUT);
	mdelay(ms);
}

#elif defined(CONFIG_SS_IFADO)

/* PADGPIO: CLK, CMD, D0-D3, card detect, power on PAD_FUART_RTS */
#define SDFD_PAD_CLK		0x0F
#define SDFD_PAD_LAST		0x14
#define SDFD_CDZ		0x16
#define SDFD_POWER		0x34
#define SDFD_DRV		BIT(7)
#define SDFD_PULL		BIT(6)
#define SDFD_GPIO		BIT(3)
#define SDFD_OEN		BIT(2)
#define SDFD_OUT		BIT(1)
#define SDFD_IN			BIT(0)
#define SDFD_MODE		PADTOP(0x61)
#define SDFD_MODE_EMMC_RST	BIT(8)
#define SDFD_MODE_CDZ		BIT(4)
#define SDFD_MODE_SD		BIT(0)
#define SDFD_SPI1_MODE		PADTOP(0x68)
#define SDFD_SPI1_MASK		(BIT(6) | BIT(5) | BIT(4))
#define SDFD_SPI1_SD_PADS	BIT(5)
#define SDFD_I2C0_MODE		PADTOP(0x6F)
#define SDFD_I2C0_MASK		(BIT(2) | BIT(1) | BIT(0))
#define SDFD_I2C0_SD_PADS	BIT(2)
#define SDFD_SD_BOOT_MODE	PADTOP(0x7A)
#define SDFD_SD_BOOT		BIT(0)
#define SDFD_CLK_300K		(7 << 2)

static int sd_card_in(void)
{
	return !(readw(PADGPIO(SDFD_CDZ)) & SDFD_IN);
}

static void sd_plat_init(void)
{
	unsigned int r;

	setbits_le16(SCGP_SD_CLK, SCGP_SD_BOOTCLK);
	clrsetbits_le16(SD_CLKGEN, 0xff, SD_CLKGEN_BOOT | SDFD_CLK_300K);

	if ((readw(SDFD_SPI1_MODE) & SDFD_SPI1_MASK) == SDFD_SPI1_SD_PADS)
		clrbits_le16(SDFD_SPI1_MODE, SDFD_SPI1_MASK);
	if ((readw(SDFD_I2C0_MODE) & SDFD_I2C0_MASK) == SDFD_I2C0_SD_PADS)
		clrbits_le16(SDFD_I2C0_MODE, SDFD_I2C0_MASK);
	clrbits_le16(SDFD_SD_BOOT_MODE, SDFD_SD_BOOT);
	clrsetbits_le16(SDFD_MODE, SDFD_MODE_EMMC_RST, SDFD_MODE_CDZ);
	clrsetbits_le16(PADGPIO(SDFD_CDZ), SDFD_GPIO, SDFD_OEN);

	for (r = SDFD_PAD_CLK; r <= SDFD_PAD_LAST; r++)
		setbits_le16(PADGPIO(r), SDFD_DRV);
}

static void sd_pads(bool on)
{
	unsigned int r;
	u16 pull;

	for (r = SDFD_PAD_CLK; r <= SDFD_PAD_LAST; r++) {
		pull = r == SDFD_PAD_CLK ? 0 : SDFD_PULL;
		if (on) {
			setbits_le16(PADGPIO(r), pull | SDFD_OEN);
		} else {
			setbits_le16(PADGPIO(r), SDFD_GPIO);
			clrbits_le16(PADGPIO(r), pull | SDFD_OUT);
			clrbits_le16(PADGPIO(r), SDFD_OEN);
		}
	}
	if (!on)
		return;
	setbits_le16(SDFD_MODE, SDFD_MODE_SD);
	for (r = SDFD_PAD_CLK; r <= SDFD_PAD_LAST; r++)
		clrbits_le16(PADGPIO(r), SDFD_GPIO);
}

static void sd_power(bool on, unsigned int ms)
{
	setbits_le16(PADGPIO(SDFD_POWER), SDFD_GPIO);
	if (on)
		clrbits_le16(PADGPIO(SDFD_POWER), SDFD_OUT);
	else
		setbits_le16(PADGPIO(SDFD_POWER), SDFD_OUT);
	clrbits_le16(PADGPIO(SDFD_POWER), SDFD_OEN);
	mdelay(ms);
}

#elif defined(CONFIG_SS_IFORD)

/*
 * Iford's SD0 pads (mmc_host/src/iford, IP_SD and PAD_SD_MD1): PADGPIO
 * D1, D0, CLK, CMD, D3, D2 from reg 0x15, card detect at 0x14, the mode in
 * PADTOP 0x61, the card powered from PAD_PM_GPIO11, PADGPIO 0x2C. Which pads
 * a board wires is in its device tree; these are the vendor's SD0 defaults.
 */
#define SDIF_PAD_FIRST		0x15
#define SDIF_PAD_LAST		0x1A
#define SDIF_PAD_CLK		0x17
#define SDIF_PULL		BIT(4)
#define SDIF_DRV		BIT(7)
#define SDIF_CDZ		0x14
#define SDIF_CDZ_IN		BIT(0)
#define SDIF_CDZ_OEN		BIT(2)
#define SDIF_MODE		0x61
#define SDIF_MODE_MASK		(BIT(12) | BIT(11) | BIT(9) | BIT(8) | BIT(5) | \
				 BIT(4) | BIT(1) | BIT(0))
#define SDIF_MODE_SD		BIT(0)
#define SDIF_MODE_CDZ		BIT(4)
#define SDIF_POWER		0x2C
#define SDIF_POWER_GPIO		BIT(3)
#define SDIF_POWER_OEN		BIT(2)
#define SDIF_POWER_OUT		BIT(1)

static int sd_card_in(void)
{
	clrsetbits_le16(PADTOP(SDIF_MODE), BIT(5) | SDIF_MODE_CDZ,
			SDIF_MODE_CDZ);
	setbits_le16(PADGPIO(SDIF_CDZ), SDIF_CDZ_OEN);
	return !(readw(PADGPIO(SDIF_CDZ)) & SDIF_CDZ_IN);
}

static void sd_plat_init(void)
{
	unsigned int r;

	clrbits_le16(CHIPTOP_ALLPAD, CHIPTOP_ALLPAD_IN);
	/* The SD clock off the 12 MHz boot clock (SC_GP_CTRL bank 0x1135) */
	setbits_le16(SCGP_SD_CLK, SCGP_SD_BOOTCLK);
	clrsetbits_le16(SD_CLKGEN, 0xff, SD_CLKGEN_ON);
	setbits_le16(PADGPIO(SDIF_CDZ), BIT(5) | BIT(4));
	for (r = SDIF_PAD_FIRST; r <= SDIF_PAD_LAST; r++) {
		if (r != SDIF_PAD_CLK)
			setbits_le16(PADGPIO(r), SDIF_PULL);
		setbits_le16(PADGPIO(r), SDIF_DRV);
	}
}

static void sd_pads(bool on)
{
	clrsetbits_le16(PADTOP(SDIF_MODE), SDIF_MODE_MASK,
			SDIF_MODE_CDZ | (on ? SDIF_MODE_SD : 0));
}

/* Card power, low active */
static void sd_power(bool on, unsigned int ms)
{
	setbits_le16(PADGPIO(SDIF_POWER), SDIF_POWER_GPIO);
	clrbits_le16(PADGPIO(SDIF_POWER), SDIF_POWER_OEN);
	if (on)
		clrbits_le16(PADGPIO(SDIF_POWER), SDIF_POWER_OUT);
	else
		setbits_le16(PADGPIO(SDIF_POWER), SDIF_POWER_OUT);
	mdelay(ms);
}

#elif defined(CONFIG_SS_INFINITY6C)

/* The SD pads' GPIO registers, PADGPIO: D1, D0, CLK, CMD, D3, D2 */
#define SD6C_PAD_FIRST		0x00
#define SD6C_PAD_LAST		0x05
#define SD6C_PAD_CLK		0x02
#define SD6C_PULL		BIT(4)
#define SD6C_OEN		BIT(2)
#define SD6C_OUT		BIT(1)
#define SD6C_DRV		BIT(7)
#define SD6C_CDZ		0x06
#define SD6C_CDZ_IN		BIT(0)
#define SD6C_POWER		0x22
#define SD6C_POWER_GPIO		BIT(3)
#define SD6C_MODE		0x67
#define SD6C_MODE_SD		BIT(8)
#define SD6C_MODE_CDZ		BIT(11)
#define SD6C_MODE_MASK		(BIT(10) | BIT(9) | BIT(8))
#define SD6C_MODE2		0x68

static int sd_card_in(void)
{
	setbits_le16(PADGPIO(SD6C_CDZ), SD6C_OEN);
	return !(readw(PADGPIO(SD6C_CDZ)) & SD6C_CDZ_IN);
}

static void sd_plat_init(void)
{
	unsigned int r;

	setbits_le16(SCGP_SD_CLK, SCGP_SD_BOOTCLK);
	clrsetbits_le16(SD_CLKGEN, SD_CLKGEN_MASK, SD_CLKGEN_BOOT);
	clrsetbits_le16(PADTOP(SD6C_MODE),
			BIT(12) | BIT(11) | SD6C_MODE_MASK,
			SD6C_MODE_SD | SD6C_MODE_CDZ);
	clrbits_le16(PADTOP(SD6C_MODE2), BIT(13) | BIT(12));
	for (r = SD6C_PAD_FIRST; r <= SD6C_PAD_LAST; r++) {
		if (r != SD6C_PAD_CLK)
			setbits_le16(PADGPIO(r), SD6C_PULL);
		setbits_le16(PADGPIO(r), SD6C_DRV);
	}
	setbits_le16(PADGPIO(SD6C_CDZ), SD6C_PULL);
}

static void sd_pads(bool on)
{
	unsigned int r;

	for (r = SD6C_PAD_FIRST; r <= SD6C_PAD_LAST; r++) {
		if (r != SD6C_PAD_CLK) {
			if (on)
				setbits_le16(PADGPIO(r), SD6C_PULL);
			else
				clrbits_le16(PADGPIO(r), SD6C_PULL);
		}
		if (on)
			setbits_le16(PADGPIO(r), SD6C_OEN);
		else
			clrbits_le16(PADGPIO(r), SD6C_OEN | SD6C_OUT);
	}
	if (on)
		setbits_le16(PADTOP(SD6C_MODE), SD6C_MODE_SD);
	else
		clrbits_le16(PADTOP(SD6C_MODE), SD6C_MODE_MASK);
}

/* Card power, low active */
static void sd_power(bool on, unsigned int ms)
{
	setbits_le16(PADGPIO(SD6C_POWER), SD6C_POWER_GPIO);
	clrbits_le16(PADGPIO(SD6C_POWER), SD6C_OEN);
	if (on)
		clrbits_le16(PADGPIO(SD6C_POWER), SD6C_OUT);
	else
		setbits_le16(PADGPIO(SD6C_POWER), SD6C_OUT);
	mdelay(ms);
}

#elif defined(CONFIG_SS_MERCURY6)

/* PADGPIO: CDZ, D1, D0, CLK, CMD, D3, D2; power on PAD_SD_GPIO0 */
#define SDM6_CDZ		0x00
#define SDM6_PAD_FIRST		0x01
#define SDM6_PAD_LAST		0x06
#define SDM6_PAD_CLK		0x03
#define SDM6_PULL		BIT(4)
#define SDM6_OEN		BIT(2)
#define SDM6_OUT		BIT(1)
#define SDM6_DRV		BIT(7)
#define SDM6_CDZ_IN		BIT(0)
#define SDM6_POWER		0x78
#define SDM6_POWER_MODE		(BIT(2) | BIT(1) | BIT(0))
#define SDM6_MODE		0x67
#define SDM6_MODE_SD		BIT(8)
#define SDM6_MODE_CDZ		BIT(10)
#define SDM6_MODE2		0x68
#define SDM6_SDPLL_TEST		SS_REG(0x1419, 0x1A)

static int sd_card_in(void)
{
	setbits_le16(PADGPIO(SDM6_CDZ), SDM6_OEN);
	return !(readw(PADGPIO(SDM6_CDZ)) & SDM6_CDZ_IN);
}

static void sd_plat_init(void)
{
	unsigned int r;

	writew(BIT(10), SDM6_SDPLL_TEST);
	setbits_le16(SCGP_SD_CLK, SCGP_SD_BOOTCLK);
	clrsetbits_le16(SD_CLKGEN, SD_CLKGEN_MASK, SD_CLKGEN_BOOT);
	clrsetbits_le16(PADTOP(SDM6_MODE),
			BIT(14) | BIT(13) | BIT(12) | BIT(10) | BIT(9) | BIT(8),
			SDM6_MODE_SD | SDM6_MODE_CDZ);
	clrbits_le16(PADTOP(SDM6_MODE2), BIT(14) | BIT(13) | BIT(12));
	setbits_le16(PADGPIO(SDM6_CDZ), SDM6_PULL | BIT(5));
	for (r = SDM6_PAD_FIRST; r <= SDM6_PAD_LAST; r++) {
		if (r != SDM6_PAD_CLK)
			setbits_le16(PADGPIO(r), SDM6_PULL);
		setbits_le16(PADGPIO(r), SDM6_DRV);
	}
	clrsetbits_le16(PADGPIO(SDM6_POWER), SDM6_POWER_MODE, SDM6_OUT);
}

static void sd_pads(bool on)
{
	unsigned int r;

	for (r = SDM6_PAD_FIRST; r <= SDM6_PAD_LAST; r++) {
		if (r != SDM6_PAD_CLK) {
			if (on)
				setbits_le16(PADGPIO(r), SDM6_PULL);
			else
				clrbits_le16(PADGPIO(r), SDM6_PULL);
		}
		if (on)
			setbits_le16(PADGPIO(r), SDM6_OEN);
		else
			clrbits_le16(PADGPIO(r), SDM6_OEN | SDM6_OUT);
	}
	if (on)
		setbits_le16(PADTOP(SDM6_MODE), SDM6_MODE_SD);
	else
		clrbits_le16(PADTOP(SDM6_MODE), BIT(9) | SDM6_MODE_SD);
}

/* Card power, low active */
static void sd_power(bool on, unsigned int ms)
{
	if (on)
		clrbits_le16(PADGPIO(SDM6_POWER), SDM6_OEN | SDM6_OUT);
	else
		clrsetbits_le16(PADGPIO(SDM6_POWER), SDM6_OEN, SDM6_OUT);
	mdelay(ms);
}

#else	/* infinity3, infinity2m, infinity6, infinity6b0: CHIPTOP's SD modes */

#if defined(CONFIG_SS_INFINITY3)
#define SD_MODE_CLR		BIT(3)
#define SD_MODE_SET		BIT(8)
#elif defined(CONFIG_SS_INFINITY2M)
#define SD_MODE_CLR		(BIT(9) | BIT(8))
#define SD_MODE_SET		BIT(8)
#else
#define SD_MODE_CLR		(BIT(8) | BIT(3) | BIT(2))
#define SD_MODE_SET		BIT(2)
#endif

/* infinity2m powers the card from PAD_TTL0, the rest from PAD_FUART_RTS */
#ifdef CONFIG_SS_INFINITY2M
#define SD_POWER_PAD		PADTOP(0x20)
#else
#define SD_POWER_PAD		PADTOP_SD_POWER
#endif

static int sd_card_in(void)
{
	setbits_le16(PM_SD_CDZ_MODE, PM_SD_CDZ_EN);
	setbits_le16(PM_GPIO_SD_CDZ, CDZ_OEN);
	return !(readw(PM_GPIO_SD_CDZ) & CDZ_IN);
}

static void sd_plat_init(void)
{
#ifdef SCGP_SD_BOOTCLK
	setbits_le16(SCGP_SD_CLK, SCGP_SD_BOOTCLK);
#endif
	clrsetbits_le16(SD_CLKGEN, SD_CLKGEN_MASK, SD_CLKGEN_BOOT);
	clrsetbits_le16(CHIPTOP_SD_MODE, SD_MODE_CLR, SD_MODE_SET);
#if defined(CONFIG_SS_INFINITY2M) || defined(CONFIG_SS_INFINITY6B0)
	setbits_le16(CHIPTOP_SD_PULL_DRV, CHIPTOP_SD_DRV | CHIPTOP_SD_PULL);
#else
	clrsetbits_le16(CHIPTOP_SD_PULL_DRV, CHIPTOP_SD_DRV, CHIPTOP_SD_PULL);
#endif
}

/* The pads to the IP with pull-ups (on), or driven low (off) */
static void sd_pads(bool on)
{
	unsigned int i;

	if (on)
		setbits_le16(CHIPTOP_SD_PULL_DRV, CHIPTOP_SD_PULL);
	else
		clrbits_le16(CHIPTOP_SD_PULL_DRV, CHIPTOP_SD_PULL);
	for (i = 0; i < 6; i++) {
		if (on)
			setbits_le16(PADTOP_SD_PAD(i), PAD_OEN);
		else
			clrbits_le16(PADTOP_SD_PAD(i), PAD_OEN | PAD_OUT);
	}
	clrbits_le16(CHIPTOP_SD_MODE, SD_MODE_CLR);
	if (on)
		setbits_le16(CHIPTOP_SD_MODE, SD_MODE_SET);
}

/* Card power, low active */
static void sd_power(bool on, unsigned int ms)
{
#if defined(CONFIG_SS_INFINITY6) || defined(CONFIG_SS_INFINITY6B0)
	/* reg_fuart_mode 1 takes the power pad */
	if (on && (readw(CHIPTOP_FUART_MODE) & 7) == 1)
		setbits_le16(CHIPTOP_FUART_MODE, BIT(2));
#endif
	clrbits_le16(SD_POWER_PAD, PAD_OEN);
	if (on)
		clrbits_le16(SD_POWER_PAD, PAD_OUT);
	else
		setbits_le16(SD_POWER_PAD, PAD_OUT);
	mdelay(ms);
}

#endif

static int ms_sd_getcd(struct mmc *mmc)
{
	return sd_card_in();
}

/*
 * As the vendor's mmc_core_init(): the clock and the SD pads to SDIO0,
 * the card powered off, then, with a card in, powered up with the clock
 * running and the IP reset
 */
static int ms_sd_init(struct mmc *mmc)
{
	clrbits_le16(CHIPTOP_ALLPAD, CHIPTOP_ALLPAD_IN);
	sd_plat_init();

	writew(FUNC_SDIO_MODE, SD_MIE_FUNC_CTL);
	clrbits_le16(SD_MODE, MODE_CLK_EN);
#ifdef CONFIG_SS_IFADO
	sd_power(false, 0);
	sd_pads(false);
	mdelay(WT_POWEROFF_MS);
#else
	sd_pads(false);
	sd_power(false, WT_POWEROFF_MS);
#endif

	if (!ms_sd_getcd(mmc))
		return -ENOMEDIUM;

#ifdef CONFIG_SS_IFADO
	sd_power(true, 0);
	udelay(10);
	sd_pads(true);
	mdelay(WT_POWERUP_MS);
#else
	sd_pads(true);
	sd_power(true, WT_POWERUP_MS);
#endif
	writew(FUNC_SDIO_MODE, SD_MIE_FUNC_CTL);
	setbits_le16(SD_MODE, MODE_CLK_EN);
	mdelay(WT_POWERON_MS);
	sd_reset();
	return 0;
}

static const struct mmc_ops ms_sd_ops = {
	.send_cmd	= ms_sd_send_cmd,
	.set_ios	= ms_sd_set_ios,
	.init		= ms_sd_init,
	.getcd		= ms_sd_getcd,
};

static struct mmc_config ms_sd_cfg = {
	.name		= "ms_sdmmc",
	.ops		= &ms_sd_ops,
	.host_caps	= MMC_MODE_4BIT | MMC_MODE_HS | MMC_MODE_HS_52MHz,
	.voltages	= MMC_VDD_27_28 | MMC_VDD_28_29 | MMC_VDD_29_30 |
			  MMC_VDD_30_31 | MMC_VDD_31_32 | MMC_VDD_32_33,
	.f_min		= 300000,
	.f_max		= 48000000,
	.b_max		= SD_MAX_BLOCKS,
	.part_type	= PART_TYPE_DOS,
};

int ms_sdmmc_initialize(void)
{
	return mmc_create(&ms_sd_cfg, NULL) ? 0 : -ENOMEM;
}

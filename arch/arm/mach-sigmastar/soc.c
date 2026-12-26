// SPDX-License-Identifier: GPL-2.0+
/*
 * SigmaStar: timer, reset, DRAM size, MIU pipe flush.
 * After the vendor U-Boot 2015.01 (arch/arm/cpu/armv7/<die>).
 */

#include <common.h>
#include <cpu_func.h>
#include <env.h>
#include <init.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <asm/arch/sigmastar.h>
#include <linux/sizes.h>

DECLARE_GLOBAL_DATA_PTR;

/*
 * PIU timer 0, free running up to its 32-bit maximum at the crystal rate,
 * as the vendor U-Boot runs it.
 */
int timer_init(void)
{
	writew(0, SS_TIMER0_CTRL);
	writew(0xffff, SS_TIMER0_MAX_L);
	writew(0xffff, SS_TIMER0_MAX_H);
	writew(SS_TIMER_EN, SS_TIMER0_CTRL);
	gd->timebase_h = 0;
	gd->timebase_l = 0;
	return 0;
}

unsigned long notrace timer_read_counter(void)
{
	u16 hi, lo;

	/* The halves are not latched together */
	do {
		hi = readw(SS_TIMER0_CNT_H);
		lo = readw(SS_TIMER0_CNT_L);
	} while (hi != readw(SS_TIMER0_CNT_H));
	return hi << 16 | lo;
}

void ss_watchdog_stop(void)
{
	writew(0, SS_WDT_CLR);
	writew(0, SS_WDT_MAX_L);
	writew(0, SS_WDT_MAX_H);
}

void reset_cpu(void)
{
#ifdef CONFIG_SS_IFADO
	setbits_le16(SS_PM_REBOOT_TYPE, BIT(2) | BIT(0));
	setbits_le16(SS_WDT_RST, SS_WDT_RST_FLAG);
#endif
	writew(0xff, SS_PM_RESET);
	writew(SS_PM_RESET_KEY, SS_PM_RESET);
	while (1)
		;
}

/*
 * The IPL has sized and trained the DDR in the package. On infinity3 and
 * infinity2m it wraps past its end, which get_ram_size() sees; the later
 * dies keep the size where their vendor U-Boot reads it.
 */
int dram_init(void)
{
#if defined(CONFIG_SS_INFINITY3) || defined(CONFIG_SS_INFINITY2M) || \
    defined(CONFIG_SS_IFADO) || defined(CONFIG_SS_IFLIEGEN)
	gd->ram_size = get_ram_size((long *)SS_DDR_BASE, PHYS_SDRAM_1_SIZE);
#else
	unsigned int log2 = SS_DDR_LOG2_MB;

	/*
	 * Iford's vendor U-Boot takes a fixed size and nothing documents the
	 * register there: trust it only when it reads as 64 MiB to 2 GiB
	 */
	if (IS_ENABLED(CONFIG_SS_IFORD) && (log2 < 6 || log2 > 11))
		gd->ram_size = get_ram_size((long *)SS_DDR_BASE, SZ_512M);
	else
		gd->ram_size = SZ_1M * (1UL << log2);
#endif
	return 0;
}

#ifdef CONFIG_SS_MMA_BOOTARGS
/*
 * U-Boot stays in the first 64 MiB, as the vendor's does
 * (CONFIG_UBOOT_RAM_SIZE), and below the kept block.
 */
ulong board_get_usable_ram_top(ulong total_size)
{
	ulong top = gd->ram_top;

#ifdef CONFIG_SS_IFLIEGEN
	/*
	 * Ifliegen's IPL leaves TF-A's SP_MIN, the kernel's PSCI, in the last
	 * 128 KiB: its SDK's U-Boot keeps to 48 MiB (CONFIG_SGS_RAM_SIZE)
	 */
	return min_t(ulong, top, SS_DDR_BASE + SZ_32M + SZ_16M);
#endif
	top = min_t(ulong, top, SS_DDR_BASE + SZ_64M);
#ifdef CONFIG_SS_KEEP_BLOCK
	top = min_t(ulong, top, ss_keep_base());
#endif
	return top;
}
#endif

#ifdef CONFIG_SS_IFLIEGEN
/*
 * Before the console: UART0 out of the URDMA's DMA mode, as the SDK's
 * hal_uart_config() takes it, once the IPL's last bytes have left. The UART
 * ignores its line control register while it receives, so it is reset and
 * hears nothing until ss_uart_rx_on().
 */
int board_early_init_f(void)
{
	int spins = 1000000;

	if (readw(SS_URDMA_CTRL) & SS_URDMA_DMA_MODE) {
		while (!(readw(SS_URDMA_TXFIFO_STS) & SS_URDMA_TXFIFO_EMPTY) &&
		       --spins)
			;
		clrbits_le16(SS_URDMA_CTRL,
			     SS_URDMA_TX_DMA_EN | SS_URDMA_RX_DMA_EN);
		spins = 1000000;
		while ((readw(SS_URDMA_CTRL) &
			(SS_URDMA_TX_BUSY | SS_URDMA_RX_BUSY)) && --spins)
			;
		clrbits_le16(SS_URDMA_CTRL, SS_URDMA_DMA_MODE);
	}
	clrbits_le16(SS_UART0_RX_ON, SS_UART0_RX_ON_BIT);
	clrbits_8(SS_UART0_SRR, SS_UART0_SRR_RUN);
	setbits_8(SS_UART0_SRR, SS_UART0_SRR_RUN);
	writeb(0, SS_UART0_IER);
	setbits_8(SS_UART0_MCR, SS_UART0_MCR_LOOP);
	spins = 100000;
	while ((readb(SS_UART0_USR) & SS_UART0_USR_BUSY) && --spins)
		;
	return 0;
}

void ss_uart_rx_on(void)
{
	setbits_le16(SS_UART0_RX_ON, SS_UART0_RX_ON_BIT);
}
#endif

/* The bank of the FSP the flash is on */
unsigned int ss_fsp_bank(void)
{
#ifdef CONFIG_SS_IFORD_FAMILY
	return SS_BANK_FSP_NONPM;
#else
#ifdef CONFIG_SS_INFINITY6E
	if ((readw(SS_CHIP_BOND) & SS_CHIP_BOND_MASK) != SS_CHIP_BOND_QFN88)
		return SS_BANK_FSP_NONPM;
#endif
	return SS_BANK_FSP_PM;
#endif
}

#ifdef CONFIG_SS_MMA_BOOTARGS
/*
 * What the arguments LX_MEM and mma_heap take, by the DDR's size: the
 * values of OpenIPC's vendor U-Boot (OpenIPC/u-boot-sigmastar, board_late_init()
 * in arch/arm/cpu/armv7/<die>/chip.c), which saved environments rely on.
 * LX_MEM is the kernel's memory, a little under the DDR's size on most
 * dies; memsz the MMA heap inside it.
 */
struct ss_mem_row {
	u16 mib;
	const char *memlx;
	const char *memsz;
};

static const struct ss_mem_row ss_mem_table[] = {
#if defined(CONFIG_SS_INFINITY6)
	{ 256, "0xFFC6000", "0xA000000" },
	{ 128, "0x7FC6000", "0x4600000" },
	{ 0,   "0x3FC6000", "0x2000000" },
#elif defined(CONFIG_SS_INFINITY6E)
	{ 1024, "0x3FFE0000", "0x1FE9C000" },
	{ 512,  "0x1FFE0000", "0x0FE9C000" },
	{ 256,  "0xFFE0000",  "0x9E9C000" },
	{ 128,  "0x7FE0000",  "0x4E9C000" },
	{ 0,    "0x3FE0000",  "0x1E9C000" },
#elif defined(CONFIG_SS_MERCURY6)
	/* 1 GiB: the Anjoy MC-D80's vendor U-Boot; below it infinity6e's rows */
	{ 1024, "0x1FFE0000", "0x1A000000" },
	{ 512,  "0x1FFE0000", "0x0FE9C000" },
	{ 256,  "0xFFE0000",  "0x9E9C000" },
	{ 128,  "0x7FE0000",  "0x4E9C000" },
	{ 0,    "0x3FE0000",  "0x1E9C000" },
#elif defined(CONFIG_SS_IFORD)
	/* The Iford SDK's own images (set_config) by DDR size; 64 MiB has none */
	{ 512, "0x1FC00000", "0x10000000" },
	{ 256, "0x10000000", "0x7000000" },
	{ 128, "0x8000000",  "0x4000000" },
	{ 0,   "0x4000000",  "0x2000000" },
#elif defined(CONFIG_SS_IFLIEGEN)
	/* The SDK's set_config by package: QFN128 128 MiB, QFN88 64 MiB */
	{ 128, "0x7FE0000", "0x5000000" },
	{ 0,   "0x3FE0000", "0x2000000" },
#elif defined(CONFIG_SS_INFINITY2M)
	/*
	 * The i2m SDK's (KERNEL_BOOT_ENV, project/configs/nvr/i2m): LX_MEM
	 * ends where its memory map (board/i2m/mmap/MMAP_I2M_<size>.h) starts.
	 * mi_sys takes its command queue and the other fixed buffers from
	 * there, and with the whole DDR given to the kernel it dies at load
	 * (BUG in MI_SYSCFG_CmdqAllocateBuffer).
	 */
	{ 256, "0xF400000", "0xA000000" },
	{ 128, "0x7F00000", "0x4600000" },
	{ 0,   "0x3F00000", "0x2000000" },
#elif defined(CONFIG_SS_I6C_FAMILY) || defined(CONFIG_SS_IFADO)
	/* these kernels want 1 MiB alignment */
	{ 256, "0x10000000", "0x0A000000" },
	{ 128, "0x8000000",  "0x4600000" },
	{ 0,   "0x4000000",  "0x2000000" },
#else	/* infinity6b0 */
	{ 256, "0xFFE0000", "0xA000000" },
	{ 128, "0x7FE0000", "0x4600000" },
	{ 0,   "0x3FE0000", "0x2000000" },
#endif
};

/* The row for this size, or the largest below it: a size the vendor has
 * no row for keeps to memory it has */
static const struct ss_mem_row *ss_mem_row(void)
{
	unsigned int mib = gd->ram_size / SZ_1M;
	const struct ss_mem_row *row = ss_mem_table;

	while (row->mib && row->mib > mib)
		row++;
	return row;
}
#endif /* CONFIG_SS_MMA_BOOTARGS */

#ifdef CONFIG_SS_KEEP_BLOCK
/*
 * The kept block: 40 KiB of DDR that a reset leaves as it was and that
 * neither U-Boot nor the kernel uses. Its first 32 KiB are for the
 * kernel's ramoops, the page after them holds the boot counter's word, which
 * U-Boot counts in and the firmware clears once it is up (bootcount-clear,
 * through /dev/mem). The kernel is told where both are: bcargs.
 *
 * The IPLs of infinity6 and later fill the DDR with a test pattern at every
 * start, all but its last 1 MiB, so the block is the DDR's last 40 KiB:
 * above LX_MEM on infinity6, 6b0 and 6e, whose LX_MEM stops short of the
 * DDR's end, and taken from the kernel by mmap_reserved= where LX_MEM is
 * all of it (infinity6c, Ifado). infinity2m's IPL fills nothing, but the
 * DDR above LX_MEM is the SDK's memory map, up to the frame buffer at its
 * end: there the block is the last 40 KiB below it, and LX_MEM is that
 * much shorter.
 */
#define SS_KEEP_SIZE		0xA000
#define SS_KEEP_RAMOOPS_SIZE	0x8000

ulong ss_keep_base(void)
{
#ifdef CONFIG_SS_INFINITY2M
	return SS_DDR_BASE + hextoul(ss_mem_row()->memlx, NULL) - SS_KEEP_SIZE;
#else
	return SS_DDR_BASE + gd->ram_size - SS_KEEP_SIZE;
#endif
}

/*
 * The boot counter (drivers/bootcount/bootcount.c, one word: the magic's
 * upper half and the count) behind the kept block's ramoops. A word the
 * firmware cleared, or one lost with the power, reads as no count.
 */
#define SS_BOOTCOUNT_ADDR	(ss_keep_base() + SS_KEEP_RAMOOPS_SIZE)

void bootcount_store(ulong a)
{
	writel((CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000) | (a & 0xffff),
	       SS_BOOTCOUNT_ADDR);
	/* In the DDR before a reset can come: the MIU buffers writes */
	ss_miu_flush();
}

ulong bootcount_load(void)
{
	u32 v = readl(SS_BOOTCOUNT_ADDR);

	if ((v & 0xffff0000) != (CONFIG_SYS_BOOTCOUNT_MAGIC & 0xffff0000))
		return 0;
	return v & 0xffff;
}

/*
 * bcargs, what the default bootargs end in: where the boot counter is and
 * where ramoops may keep its records, and on the dies that need it the
 * argument that takes the block from the kernel. An environment saved by
 * an earlier build has bootargs without it: those get it too, at every
 * boot and without saving -- where `ref' names the variable the block's
 * place depends on, only if they take the kernel's memory from it.
 */
static void ss_set_keep_env(const char *ref)
{
	static const char *const vars[] = { "bootargs", "bootargsnfs" };
	static const char add[] = " \\${bcargs}";
	ulong base = ss_keep_base();
	char buf[CONFIG_SYS_CBSIZE];
	int i, n;

	n = snprintf(buf, sizeof(buf),
		     "bootcount=0x%lx ramoops.mem_address=0x%lx ramoops.mem_size=0x%x",
		     base + SS_KEEP_RAMOOPS_SIZE, base, SS_KEEP_RAMOOPS_SIZE);
	if (IS_ENABLED(CONFIG_SS_INFINITY6C) || IS_ENABLED(CONFIG_SS_IFADO))
		snprintf(buf + n, sizeof(buf) - n,
			 " mmap_reserved=bootcount,miu=0,sz=0x%x,max_start_off=0x%lx,max_end_off=0x%lx",
			 SS_KEEP_SIZE, base - SS_DDR_BASE,
			 base - SS_DDR_BASE + SS_KEEP_SIZE);
	env_set("bcargs", buf);

	for (i = 0; i < ARRAY_SIZE(vars); i++) {
		const char *v = env_get(vars[i]);

		if (!v || strstr(v, "${bcargs}") || (ref && !strstr(v, ref)))
			continue;
		if (strlen(v) + sizeof(add) > sizeof(buf))
			continue;
		strcpy(buf, v);
		strcat(buf, add);
		env_set(vars[i], buf);
	}
}
#endif /* CONFIG_SS_KEEP_BLOCK */

#ifdef CONFIG_SS_MMA_BOOTARGS
void ss_set_mem_env(void)
{
	const struct ss_mem_row *row = ss_mem_row();

	env_set("memlx", row->memlx);
	/* mma_size, when set, is the MMA heap the user wants instead of the table's */
	env_set("memsz", env_get("mma_size") ?: row->memsz);
#ifdef CONFIG_SS_INFINITY2M
	{
		/* LX_MEM ends where the kept block starts */
		char lx[16];

		snprintf(lx, sizeof(lx), "0x%lX", ss_keep_base() - SS_DDR_BASE);
		env_set("memlx", lx);
		ss_set_keep_env("${memlx}");
	}
#elif defined(CONFIG_SS_KEEP_BLOCK)
	ss_set_keep_env(NULL);
#endif
#ifdef CONFIG_SS_INFINITY2M
	/*
	 * mma_memblock_remove=1 is in the default bootargs (openipc-common.h),
	 * but an environment saved by an earlier build keeps its own: give
	 * those the flag too, at every boot and without saving, when they pass
	 * the MMA heap and do not set it already.
	 */
	{
		static const char *const vars[] = { "bootargs", "bootargsnfs" };
		static const char flag[] = " mma_memblock_remove=1";
		char buf[CONFIG_SYS_CBSIZE];
		int i;

		for (i = 0; i < ARRAY_SIZE(vars); i++) {
			const char *v = env_get(vars[i]);

			if (!v || !strstr(v, "mma_heap=") ||
			    strstr(v, "mma_memblock_remove"))
				continue;
			if (strlen(v) + sizeof(flag) > sizeof(buf))
				continue;
			strcpy(buf, v);
			strcat(buf, flag);
			env_set(vars[i], buf);
		}
	}
#endif
}
#endif

/*
 * The MIU buffers writes: what the CPU stored is in DDR, for a DMA engine
 * to read, once the L3 bridge's flush reports done.
 */
void ss_miu_flush(void)
{
#ifdef CONFIG_SS_IFORD_FAMILY
	/* No MIU pipe to flush, as the vendor's chip.c says */
	return;
#endif
	int spins = 1000000;

	writew(0x10, SS_L3_FLUSH);
	writew(0x11, SS_L3_FLUSH);
	while (!(readw(SS_L3_FLUSH_STATUS) & SS_L3_FLUSH_DONE) && --spins)
		;
}

#ifdef CONFIG_DISPLAY_CPUINFO
int print_cpuinfo(void)
{
	printf("CPU:   SigmaStar %s (chip id %02x)\n", CONFIG_PRODUCT_SOC,
	       readw(SS_CHIP_ID) & 0xff);
	return 0;
}
#endif

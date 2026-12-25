/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the normal world asks for by SMC: PSCI 1.1 and the fuse service, as from the vendor's TF-A. */
#include "monitor.h"

#define ARCH_VERSION		0x80000000u
#define ARCH_FEATURES		0x80000001u
#define ARCH_SOC_ID		0x80000002u
#define ARCH_WORKAROUND_2	0x80007FFFu
#define SMCCC_1_2		0x00010002u
#define SOC_JEP106		0x8192
#define NO_SUCH_ID		-3u
#define SIP_FUSES		0x82000300u
#define SIP_COUNT		0x8200FF00u
#define SIP_UID			0x8200FF01u
#define SIP_REVISION		0x8200FF03u
#define STD_COUNT		0x8400FF00u
#define STD_UID			0x8400FF01u
#define STD_REVISION		0x8400FF03u
#define STD_CALLS		0x12
#define PSCI			0x84000000u
#define CALL_64			0x40000000u

enum {
	PSCI_VERSION, PSCI_CPU_SUSPEND, PSCI_CPU_OFF, PSCI_CPU_ON, PSCI_AFFINITY_INFO,
	PSCI_SYSTEM_OFF = 8, PSCI_SYSTEM_RESET, PSCI_FEATURES, PSCI_SYSTEM_SUSPEND = 14,
};
/* the 64-bit numbers are only known to PSCI_FEATURES */
#define PSCI_CALLS		0x471Fu
#define PSCI_CALLS_64		0x401Au
#define PSCI_1_1		0x00010001u

#define SUCCESS			0u
#define NOT_SUPPORTED		-1u
#define INVALID_PARAMETERS	-2u
#define DENIED			-3u
#define ALREADY_ON		-4u
#define ON_PENDING		-5u

#define STATE_RESERVED		0xFCFEFFFFu
#define STATE_POWER_DOWN	0x00010000u
#define STATE_LEVEL(s)		((s) >> 24)
#define LEVEL_SYSTEM		2

#define CORES			2
enum { CORE_ON, CORE_OFF, CORE_PENDING };

#define CORE_WAKE		REG(0x1020, 0x15)
#define SRAM_OPEN		REG(0x11FE, 0x21)
#define GICC_CTLR		0x16002000u
#define GICC_NO_BYPASS		0x1E0
#define PM_POR			REG(0x0006, 0x01)
#define WDT_CLEAR		REG(0x0030, 0x02)
#define CHIP_REVISION		REG(0x001E, 0x67)
#define FLASH_RESET		REG(0x003F, 0x1D)
#define CHIP_RESET		REG(0x000E, 0x2E)
#define CHIP_RESET_KEY		0x79

#define SCR_WAKE		6

#define OTP_ANSWER		(4 + 512)

struct core {
	uint32_t state, entry, arg, unused;
};

/* at the start of the DRAM: what the loader looks for, the rest is Linux's */
struct mark {
	uint32_t magic[2], entry, entry_high, count, status, password;
};

extern struct core cores[CORES];
extern uint32_t resume_at[2];
extern const uint8_t psci_start[], psci_resume[], sleep_start[], sleep_end[];

void __attribute__((noreturn)) core_wait(void);
void __attribute__((noreturn)) core_restart(uint32_t entry, uint32_t arg);
void cache_off(uint32_t levels);
void __attribute__((noreturn)) sram_run(uint32_t entry);
void smc_call(uint32_t *r);

void wait_us(uint32_t us)
{
	uint32_t start = timer();

	while (timer() - start < us * SOC_ARCH_TIMER)
		;
}

static void wfi(void)
{
	asm volatile("dsb; wfi");
}

static struct core *this_core(void)
{
	uint32_t id;

	asm volatile("mrc p15, 0, %0, c0, c0, 5" : "=r" (id));
	return &cores[id & (CORES - 1)];
}

static struct core *find_core(uint32_t affinity)
{
	affinity &= 0xFFFFFF;
	return affinity < CORES ? &cores[affinity] : 0;
}

static int alone(void)
{
	return cores[this_core() == &cores[0]].state == CORE_OFF;
}

static uint32_t interrupt_waits(void)
{
	uint32_t v;

	asm volatile("mrc p15, 0, %0, c12, c1, 0" : "=r" (v));
	return v;
}

static uint32_t core_on(uint32_t affinity, uint32_t entry, uint32_t arg)
{
	struct core *c = find_core(affinity);
	uint16_t wake;

	if (!c)
		return INVALID_PARAMETERS;
	if (c->state == CORE_ON)
		return ALREADY_ON;
	if (c->state == CORE_PENDING)
		return ON_PENDING;
	c->entry = entry;
	c->arg = arg;
	asm volatile("dsb");
	c->state = CORE_PENDING;
	asm volatile("dsb");
	wake = 3 << (c - cores) * 2;
	do
		w16(CORE_WAKE, wake);
	while (r16(CORE_WAKE) != wake);
	asm volatile("dsb; sev");
	return SUCCESS;
}

static void __attribute__((noreturn)) core_off(void)
{
	struct core *c = this_core();

	cache_off(1);
	w32(GICC_CTLR, GICC_NO_BYPASS);
	c->state = CORE_OFF;
	asm volatile("dsb");
	core_wait();
}

/* the DRAM sleeps and the power goes; the loader comes back to psci_resume */
static uint32_t system_suspend(uint32_t entry, uint32_t arg)
{
	volatile struct mark *m = (volatile struct mark *)DRAM;
	const uint32_t *from = (const uint32_t *)sleep_start;
	uint32_t at;

	if (!alone())
		return DENIED;
	if (interrupt_waits())
		return SUCCESS;
	resume_at[0] = entry;
	resume_at[1] = arg;
	cores[0].state = CORE_ON;
	cores[1].state = CORE_OFF;
	cache_off(2);
	w32(GICC_CTLR, GICC_NO_BYPASS);
	rmw8(SRAM_OPEN, 1, 0);
	m->magic[0] = 0x5F474953;
	m->magic[1] = 0x00525453;
	m->entry = (uint32_t)psci_resume;
	m->entry_high = 0;
	m->status = 1;
	m->password = 0x5A5A55AA;
	for (at = SRAM; from < (const uint32_t *)sleep_end; at += 4)
		w32(at, *from++);
	asm volatile("dsb");
	sram_run(SRAM | 1);
}

/* a core has no power switch of its own: it waits, and starts again where a real one would */
static uint32_t core_suspend(uint32_t state, uint32_t entry, uint32_t arg)
{
	uint32_t scr;

	if (state & STATE_RESERVED || STATE_LEVEL(state) > LEVEL_SYSTEM ||
	    (!(state & STATE_POWER_DOWN) && STATE_LEVEL(state)))
		return INVALID_PARAMETERS;
	if (state & STATE_POWER_DOWN) {
		if (STATE_LEVEL(state) == LEVEL_SYSTEM && alone())
			return system_suspend(entry, arg);
		if (interrupt_waits())
			return SUCCESS;
		cache_off(1);
	}
	asm volatile("mrc p15, 0, %0, c1, c1, 0" : "=r" (scr));
	asm volatile("mcr p15, 0, %0, c1, c1, 0; isb" : : "r" (scr | SCR_WAKE));
	wfi();
	asm volatile("mcr p15, 0, %0, c1, c1, 0; isb" : : "r" (scr));
	if (state & STATE_POWER_DOWN)
		core_restart(entry, arg);
	return SUCCESS;
}

static void __attribute__((noreturn)) reset(void)
{
	rmw16(PM_POR, 0, 1);
	rmw16(WDT_CLEAR, 0, 1);
	for (;;) {
		if (r16(CHIP_REVISION) >> 8 <= 1) {
			rmw16(FLASH_RESET, 0, 2);
			rmw16(FLASH_RESET, 4, 0);
			rmw16(FLASH_RESET, 0, 8);
		}
		wait_us(15000);
		w8(CHIP_RESET, CHIP_RESET_KEY);
	}
}

/* there is nothing to cut the power for good */
static void __attribute__((noreturn)) stop(void)
{
	for (;;)
		wfi();
}

static uint32_t psci_features(uint32_t call)
{
	uint32_t calls = call & CALL_64 ? PSCI_CALLS_64 : PSCI_CALLS;

	if (call == ARCH_VERSION)
		return SUCCESS;
	if ((call & ~(CALL_64 | 0x1F)) == PSCI && calls >> (call & 0x1F) & 1)
		return SUCCESS;
	return NOT_SUPPORTED;
}

static uint32_t psci(uint32_t call, uint32_t a, uint32_t b, uint32_t c)
{
	struct core *k;

	if (psci_features(call))
		return NOT_SUPPORTED;
	switch (call & 0x1F) {
	case PSCI_VERSION:
		return PSCI_1_1;
	case PSCI_CPU_SUSPEND:
		return core_suspend(a, b, c);
	case PSCI_CPU_OFF:
		core_off();
	case PSCI_CPU_ON:
		return core_on(a, b, c);
	case PSCI_AFFINITY_INFO:
		k = find_core(a);
		return k && !b ? k->state : INVALID_PARAMETERS;
	case PSCI_SYSTEM_OFF:
		stop();
	case PSCI_SYSTEM_RESET:
		reset();
	case PSCI_FEATURES:
		return psci_features(a);
	case PSCI_SYSTEM_SUSPEND:
		return system_suspend(a, b);
	}
	return NOT_SUPPORTED;
}

static uint32_t arch_features(uint32_t call)
{
	if (call == ARCH_WORKAROUND_2)
		return INVALID_PARAMETERS;
	return call >= ARCH_VERSION && call <= ARCH_SOC_ID ? SUCCESS : NOT_SUPPORTED;
}

static void uid(uint32_t *r, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
	r[0] = a;
	r[1] = b;
	r[2] = c;
	r[3] = d;
}

/* r0 to r12 of the caller, r0 to r3 are the answer */
void smc_call(uint32_t *r)
{
	uint32_t call = r[0];

	if ((call & ~0x1F) == PSCI) {
		r[0] = psci(call, r[1], r[2], r[3]);
		return;
	}
	switch (call) {
	case ARCH_VERSION:
		r[0] = SMCCC_1_2;
		break;
	case ARCH_FEATURES:
		r[0] = arch_features(r[1]);
		break;
	case ARCH_SOC_ID:
		r[0] = r[1] > 1 ? NO_SUCH_ID : r[1] ? 0 : SOC_JEP106;
		break;
	case ARCH_WORKAROUND_2:
		break;
	case SIP_FUSES:
		if (r[4] >= DRAM && r[4] < (uint32_t)psci_start - OTP_ANSWER && !(r[4] & 1))
			otp_call(r[1], r[2], r[3], r[4]);
		break;
	case SIP_COUNT:
		r[0] = 4;
		break;
	case SIP_UID:
		uid(r, 0xB1DCCB02, 0xE94CB670, 0x8E0F99B1, 0x339B40FB);
		break;
	case STD_COUNT:
		r[0] = STD_CALLS;
		break;
	case STD_UID:
		uid(r, 0x108D905B, 0x47E8F863, 0xFBC02DAE, 0xE2F64156);
		break;
	case SIP_REVISION:
	case STD_REVISION:
		r[0] = 0;
		r[1] = 1;
		break;
	default:
		r[0] = NOT_SUPPORTED;
	}
}

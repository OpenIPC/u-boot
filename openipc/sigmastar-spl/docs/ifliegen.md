# ifliegen: SSC034A (QFN128), SSC034B (QFN88), two Cortex-A7

Read ifado.md first: same "IMG_LD" framework, headers, flash tables, signatures. Only what differs is here.

Vendor images: openipl-vendor/ifliegen, 56 distinct. Reference IPL a51d92fe (NOR, all packages). OpenIPC ships 113ec602 +
5091193c (SSC034A) and c1b1b072 + a6eff8b3 (SSC034B) for NOR, 16c0f1cd / 8138b734 for NAND, and one TF-A.

## Packages, and one image for all
| 101E.48 & 0x3F | package | DRAM |
|---|---|---|
| 00 04 | QFN88 | DDR2-1333 64 MB |
| 01 05 | QFN88 | DDR3-2133 128 MB |
| 09 0A 0D 0E | QFN128 | DDR3-2133 128 MB |

SSC385 and SSC387 are QFN88 with DDR2, SSC385D is QFN88 with DDR3.
Others halt, as at the vendor. The per-part files only lack the other package's tables; the values are the same.
**Our ssc034a, ssc034b, ssc385, ssc385d and ssc387 builds are byte for byte the same, no SOC_CONFIG_<part> is needed.**

## Boot chain
Boot ROM -> IPL (SRAM) -> TF-A or our monitor in the last 128 KiB of the DRAM (secure monitor) -> IPL_CUST 0x22400000 or U-Boot 0x23E00000 in the
**non-secure world, SVC**.

NOR: IPL 0 (slot 0xC000), flash record 0xC000, partitions 0xD000, chip list 0xE000, IPL_CUST 0x16000, TF_A 0x1D000 (vendor), UBOOT
0x24000, ENV 0x40000. NAND blocks: CIS 0, IPL 1, IPL_CUST 2, TF_A 3, UBOOT 4-5.

### The secure monitor: ours, and the vendor's TF-A
The kernel's device tree has `enable-method = "psci"`, `method = "smc"`, so something has to stay in the secure world. Linux leaves
it only the last 128 KiB: 0x23FE0000 with 64 MB, 0x27FE0000 with 128 MB. We work the address out from the DRAM size.

**The default is ours, src/soc/ifliegen/psci.S, monitor.c, otp.c and sleep.c**, 5.3 KB, copied out of the IPL; a TF_A partition is not needed or read. It
- sets CNTFRQ (6 MHz), makes the GIC-400's interrupts (0x16001000, 0x16002000) non-secure with priority 0x80, sets the CPU
  interface to 0x1E9 (no bypass), gives the coprocessors to the normal world, clears the SRAM and opens it (11FE.21 bit 0;
  11FE.20 bit 0 too on a part with 101F.30 bit 9), and enters the next stage there: all as TF-A leaves it;
- releases the second core from the boot ROM (address 1020.14 low, .13 high, 1020.16 = 0xBEEF) into its own wait loop;
- answers every call TF-A does, with the same values: PSCI 1.1 (VERSION, CPU_SUSPEND, CPU_OFF, CPU_ON, AFFINITY_INFO, SYSTEM_OFF,
  SYSTEM_RESET, FEATURES, SYSTEM_SUSPEND), SMCCC 1.2 with the SoC ID, the UIDs, counts and revisions, and the fuse service. The rest,
  and all 64-bit numbers (0xC...), is NOT_SUPPORTED.

SYSTEM_SUSPEND (the other core has to be off) writes back the caches, leaves "SIG_STR", the address to come back to and 5A5A55AA at
the start of the DRAM and copies sleep.c to the SRAM. That stops the DRAM's clients, takes the CRC the kernel may have asked for
(`suspend_crc=`), puts the DRAM into self-refresh, turns its PHY and PLL off and writes 0A5A, then 0A58 to 103E.09 (103E.35 if 101E.48
bits 3-4 are 1). **That is a pin: the board has to cut the power on it and restore it on the alarm.** Without that the chip stands
still until a power cycle, with the vendor's too. The kernel's RTC driver has left CBA0 in 0034.42, by which the loader (RESUME) knows
to wake the DRAM and jump back. The RTC keeps that mark when the camera loses power asleep, the DRAM keeps nothing: the vendor's
loader then stands still at "nothing to resume" until the next power cycle. Ours clears the mark, resets the chip and starts normally.
1004.00 counts the steps, A001 to A005.

CPU_SUSPEND to standby is a WFI. To power-down it is one too, a core has no switch, but ours then starts the core at the address it was
given; the vendor's never comes back. SYSTEM_OFF stops the core that called and cuts no power, as at the vendor.

Fuse service, SMC 82000300: r1 = 1 write, 2 read; r2 = field << 24 | byte; r3 = value, in place in the byte for a field of a few bits;
r4 = physical address for the answer: u16 status, u16 length, the bytes. r0 comes back as it was. Fields may have others that lock them
for writing and reading (half the lock's bits set are enough). 0B9-36C left the factory with a pattern and can be written once, byte by
byte; elsewhere bits can only be added. 101F.0F = A5 lifts both. Status 0, FF01 no such field, FF02 beyond its end, FF03 not allowed,
FF05 locked, already written or not taken. **It burns fuses for whoever may make an SMC**, that is the kernel.
The secure world's MMU stays off, so all of the monitor's memory is uncached and needs no upkeep.

`TFA=1` loads the vendor's from the TF_A partition: ifliegen-tf-a.bin, uImage, not compressed, 25504 bytes, TF-A 2.5 SP_MIN,
position independent, arguments r0 = next stage, r1 = 0, r2 = 1, r3 = 0. The vendor's IPL takes its address from the uImage header (load = entry). Without
the partition (or with a bad one) U-Boot is entered in the secure world with "Linux will have no PSCI"; with signing on that is an
error instead. TF-A prints through the UART's DMA FIFO (1107.17) and **waits for ever if the UART is not in that mode**: we leave
it on. The SDK archives have no source for it.

## Hardware notes
- Delays: CNTPCT at 6 MHz. The SRAM is **not** given away: no image and no trace touches bank 1121.
- No write pipe flush: miu_flush() is empty.
- Boot times at 0x20002000 for the kernel, copied from SRAM once DRAM runs.
- 1122.00 = 0x9D; 1018.1F = 0x9D too unless 101F.30 bit 9 (secure part) is set.
- Boot source 0038.70 & 0x54BE: 02 NOR, 20 SD then NOR, 04 NAND, 10 SD then NAND, 88 or 408 eMMC, 1000 USB, 4000 unknown
  (the vendor's loader stops there, so do we). Serial: 1004.03 = 0x1C06 from the boot ROM.
- Flash clock by the record's MHz: from 133 synthesizer 1039 = 19FC27, 104-107 = 427627, both 1016.2A = 4; from 108 1038.32
  field 0800, from 86 0400, else 0C00, 1016.2A = 0; then 1016.2A |= 0x10.
- NAND: the same clocks without the synthesizer; the pads of spinand.md's hooks table are the vendor's (same step in all
  six NAND builds) and set by soc_flash_clocks(), which soc_nand_setup() calls again. **100E.66/67 is a timer that ends a chip
  select: 30/8000 between transfers, but the vendor has 0/4000 (off) at every BDMA**, and lets the chip go afterwards by
  writing 0/8000, then 30/8000. The vendor's chip select is by hardware throughout (100E.0A = 0, no software write).
  spinand.c has no hook for that switch, so SOC_NAND_SOFT_CS stays 1: software holds the chip, soc_nand_setup() turns the timer
  off, as infinity6c does for its NAND, and nor_release() puts 30/8000 and 0A = 0 back before U-Boot. With a hook around
  read_bdma() (on: 66 = 0, 67 = 8000, wait for 77 & 7C00 == 0, 67 = 4000; off: 66 = 0, 67 = 8000, wait, 67 = 4000, 66 = 30, 67 = 8000)
  it can be 0. QEMU does not model the timer and boots with either. SD, eMMC: pads and clocks in
  slot_ifliegen.c. SD and eMMC builds leave the flash controller alone. USB: src/store/usb.c, UPLL and UTMI as in soc.c.
- RSA engine memory (word address through 1122.22): signature 0x000, exponent 0x080, key 0x100, result 0x180. ifado has
  0x80, 0, 0x40, 0xC0. Key type in fuse 1023.1E bits 4-5: RSA-2048, RSA-4096, two elliptic curves.
- eMMC boot partition: IPL, IPL_CUST, UBOOT, then TF_A, **without room for signatures between unsigned images**.
- OpenIPC's SSC034B image has a placeholder flash record (ID eeee00). The vendor finds the chip in the list and rewrites the
  record at the first boot. We take it from the list each time; FLASH_TABLE_UPDATE=1 writes it.

## Options of this family (all off but RESUME)
| option | what | bytes, alone |
|---|---|---|
| - | NOR, our monitor | 23552 of 49152 |
| TFA=1 | the vendor's TF-A instead of our monitor | 21808 |
| NAND=1, SD=1, EMMC=1, USB=1 | shared stores, picked by the straps; all four 35488 | 28064, 27088, 25200, 26528 |
| RESUME=0 | does not go back to a suspended kernel; the default is 1 | 22288 |
| BOOT_WATCHDOG=0 | does not start the watchdog, for a U-Boot that does not stop it; the default is 10 s | 23520 |
| FAST_BOOT=1, 2, 3 | Linux; RTOS; Linux + RTOS on the second core | 25744, 25680, 26256 |
| AB_SLOTS=1 (with FLASH_TABLE_UPDATE=1) | counts the A/B slots in ENV, ENV1; NOR only | 25792 |
| TZ_OPEN=1 | opens the bus for an OP-TEE, below | 23872 |
| DDR_SET=1 | DDR values of the dual-OS and UART builds | 23552 |
| DDR_MODE_AGAIN=1 | package 04 sets the DRAM's modes a second time, as the SDK's builds do; loaders on SSC385 cameras do not | 23648 |

## What the other builds do
**A/B** (90bf875a NOR, 9b62772b NAND). A step in the IPL reads both environments (0x1000 bytes: CRC, serial, data; U-Boot's
redundant format) and `slot_number`, `slot_metadata` ("0x7f,0x7e": bits 0-3 priority, 4-6 tries, 7 successful). It takes the
highest priority among slots with tries or success, a successful one on a tie, takes one try off if it is not successful, and
writes `slot_select`, `slot_number`, `slot_metadata` to the other copy with serial + 1. **It loads nothing by slot**: the
choice is for U-Boot and Linux. Done as AB_SLOTS. NAND is not ported: spinand.c does not write partitions. This build is
57904 bytes and does not fit OpenIPC's 0xC000 slot.

**Fast** (f6661da8 + 88458b70). IPL_CUST waits bootdelay x 1 s (20 ms if 0 or unset) for Enter or `u`, else loads
KERNEL and rootfs (a uImage with its own address), makes ATAGs at 0x20000000 from `bootargs`, and enters Linux with r0 = r1 = 0,
r2 = tags, no device tree (the kernel has it inside). FAST_BOOT=1 does that with infinity6c's fastboot.c.

**Dual-OS** (c03c9b5a + 5e602612) and **lightning** (NAND, 80d372f5 + 648d753a). As fast, plus an RTOS (id 9) with its
own ATAGs from `bootargs_rtos`. `rtos_master=N`: the RTOS runs on core N, 0: on the first core and it starts Linux. Dual-OS starts
the core through 1020.13-15 from the secure world, lightning with PSCI CPU_ON. FAST_BOOT=3 does the PSCI way. Both route a second UART by
package before anything else (103C.60): not done, it is the RTOS's console. Not covered: a real RTOS (none available).

**OP-TEE** (nor_optee, nand_optee). If 101F.30 bit 9 is set, all bus guards are opened first: TZ_OPEN=1. Then TF_A, IPL_CUST
and OPTEE (id 5) are loaded, the DRAM guards set (11DE.30-3B, 114F.01, 1618.02-05, .23, .24, .33, .34, .79, with the ranges
of OP-TEE and its shared memory) and TF-A entered with r3 = OP-TEE's entry. Loading is **not ported**: no OP-TEE image for the chip
to test with, and wrong guards lock up the DRAM.

**NAND with CIS writing, NAND copies**: see spinand.md. **UART build** (8a3d8700): no step table, serial only; same DDR values as
dual-OS but bond 04's synthesizer. Ours: UART_LOAD, console taken out of DMA mode for it. IPL_CUST's serial upgrade uses an RX DMA
ring (1107.00 = 0A, .02 = 3008, .08/.09 buffer, .0A = 40, .0D = 6): not ported, xmodem and loady of U-Boot do it.
**USB build**: IPL and IPL_CUST load from a stick; USB=1. **WB1G** (c5284764): only package 01, same values.
**fpga** (59e38a1e, f5d0e1f9), **pz1** (a349eb66): emulation platforms without this DRAM or clocks: not ported.

## Vendor functions
IPL, addresses of a51d92fe:

| what | where | status |
|---|---|---|
| start, vectors, MMU, caches, division | a0000000-0600 | done: start.S, cpu.S; vectors to loops not ported |
| banner, heap, "SHMEM", reserved ranges, records, step runner | 06c8 0d2c 2538-2680 295c-2b3c 2c2c 32bc-3514 3534 3628 a430-a450 a60e a614 | not needed: C calls; boot times log.c; share() makes the blocks IPL_CUST wants |
| UART, printf | 188c 197c 19a8 0d80-0ebe 26ec-292c 2b24 | done: console.c; own print |
| second UART step, 2c1c; audio codec 12a4; watchdog for resume 2a04 | | done |
| fuses 101f, 1023 | 0ef0 3a20 | done: efuse() |
| boot reason | 597c | done, always: resume needs it; the text is RESET_CAUSE |
| CPU, bus, UART clocks; region and disabled part check | 5acc 2ce4 | done; the checks are DISABLED_HALT |
| flash pads, clock | 1f58 2068 1650 1754 17d8 a338 | done |
| RTC clock, PLL | 1848 186c | done |
| DRAM: early, trim, pll, size, bist, reinit, arbiter | 19ec 1a1c 5d14 5de0 5e00 5d90 1d48 1d70 2a60 326c a234 | done |
| DRAM setup, 8 packages; with self-refresh kept | 70d8 6164-6bbc a628-b9dc | done, both |
| DRAM wake, resume | 5e2c 3874 | option RESUME |
| analog trims, USB, EMAC PHY from fuses | 2098 a2d8 | done |
| FSP, QSPI, BDMA, status, erase, program | 1456-14e0 3010-315e 4a28-5124 56fc a36c-a3e8 a544-a5d0 | done: ifado's nor.c |
| NOR start, record, list, unlock, quad | 52b8 1e1c-1ecc 2d48 2e20 a478 | done; rewriting is FLASH_TABLE_UPDATE |
| read phase search for DTR chips (0xED, 0xEE) | 2e8c | not ported: they are read with 0x0B at 54 MHz |
| serial receive | a4d0 | shared uart.c |
| loader, image types, jump | 3758 36f0 3a90 3b88 bee0 c224 | done: load.c, uimage.c, cust.c, flash.c |
| SHA-256, AES, RSA, PSS | 070c-0cce 0f24-1238 3c20-3e88 43ec 49f0 bfac c174 1d78 1dc8 a5e2 | option AUTH |
| elliptic curve signatures | 3ea0 3f04 | not ported: no key or signed image to test with; such a part stops with a message |

IPL_CUST (5091193c): no SoC init. Its printf, heap, flash, engine and header functions are the IPL's again at other
addresses. Own ones: flash clock without tables 2f20 (done), XZ 3bac 4640 (shared), U-Boot loader 54d0 (done), RX ring (above).

## On purpose different
- IPL_CUST is skipped; CHAIN_CUST=1 starts it as the vendor does.
- Read phases of DTR chips, see above; the vendor also stores the found phase in byte 0x1E of the record.
- Chip select by software, by hardware at the vendor.
- A second BIST failure stops; an unknown strap says so. Limits on polls.
- PSS with RSA-4096: the vendor's loop never ends, ours works.
- RESUME does not do lightning's CRC of the DRAM.
- Monitor: no messages on the console; a power-down CPU_SUSPEND comes back; a core that was just stopped can be started at once.
  Fuse writes end at the end of the field (the vendor's go up to four bytes beyond it) and at the first refused byte; the answer has to
  be at an even address in the DRAM below the monitor, else nothing is done.
- AB_SLOTS starts U-Boot where the vendor halts (no slot left), and leaves a flash without a valid environment alone: the
  vendor writes one with only the slot variables, which hides U-Boot's default environment. Four slots work; the vendor's buffer
  is too short for them: it reads the fourth as 0, saves that and crashed in our run.
- FAST_BOOT: the key wait is 20 ms whatever bootdelay is; a bad kernel goes on to U-Boot; r1 is 0x572 in the dual mode.

## Files that shadow shared ones, and what to merge
| file | why | merge |
|---|---|---|
| console.c | TF-A needs the UART's FIFO mode; in it the UART's LSR never says empty on a real SSC385, only 1107.1C counts | FIFO mode as a macro in the shared one; generic timer as ifado |
| auth.c | ifado's but for the key type fuse and the RSA memory map | those as macros in ifado's (SOC_KEY_FUSE, SOC_KEY_RSA4096, SOC_RSA_OUT/SIG/KEY/EXP) |
| nor.c | includes ifado's, adds nor_write() for AB_SLOTS | a public erase and program |
| emmc.c | includes the shared one with AUTH_SIG 0 when not signed | the gap per family |
| ipl.ld | 0x210 instead of 0x110 bytes between image and .bss: **a 4096-bit key behind the image was overwritten by .bss** | for all |
| soc.h: UBOOT_MAX | U-Boot may only grow to TF-A | `#ifndef` in load.h |
From ifado by vpath, unchanged: nor.c, uimage.c, cust.c, start.S. From infinity6c: fastboot.c (included), lz4.c.

## On silicon

One SSC385 camera (package 04, 64 MiB, SPI NOR) starts with it from a whole-flash image: DRAM start and memory
test, NOR read, the monitor, U-Boot, OpenIPC's Linux. The second core also came up later, from the running system.
It also started after a dozen power-ons in a row with the watchdog running into U-Boot. From Linux, a watchdog left to run out resets
the chip and the next start is a normal one.
Not run on silicon: the other packages, SPI NAND, SD, suspend, the fuse service.

Do not write to the DMA's FIFO (1107.17) for debugging once U-Boot has left DMA mode: a build whose second core did
that hung where Linux opens its console, and the same build without it starts.

## Checks (in an emulator)
- ifliegen_builds.py: every vendor build with a step table against ours with the matching options, 8 packages, random fuses,
  reset values, DRAM sizes and BIST failures; register writes in order and delays. 1840 runs, 784058 events, 471 halts on both sides,
  152 double BIST failures, 0 mismatches. Known differences are taken out only where they are as described in the tool: second
  UART, 1659.0D, DMA console, flash pads. Skipped: 3 emulator builds, the UART build (no step table), WB1G.
- ifliegen_bootcheck.py (Unicorn, reset to U-Boot): 109 boots, 25 flash records, 0 differ but for the watchdog, which ours must have started.
- ifliegen_auth.py: 80 signed or encrypted boots, damaged and unsigned TF-A too, 0 differ. The engine models are ours.
- ifliegen_slots.py: 39 environments byte for byte as the vendor's A/B build, 4 of our own.
- ifliegen_systems.py (QEMU): a small program in place of U-Boot, Linux and RTOS prints registers, world, tags and PSCI's
  answers and starts the second core. All 8 packages the same as the vendor's chain with our monitor and with TFA=1; so is FAST_BOOT=1.
- ifliegen_stores.py: NAND 4, SD 6 in QEMU, eMMC 8 in Unicorn (QEMU has none), damaged and missing parts included.
- ifliegen_monitor.py (Unicorn): 1909 fuse calls with random fuses and locks, 576 ways to sleep; register accesses, delays and answers
  as the vendor's TF-A.
- ifliegen_calls.py (QEMU): 284 answers of the monitor, the same as the vendor's.
- Linux 4.9.84 with our monitor (QEMU): two CPUs, 20 times CPU 1 off and on, half of them under load, reboot; `echo mem >
  /sys/power/state` and back through the loader, both cores up. **The power cut was a reset by hand there**: QEMU has neither the pin
  nor self-refresh, the CRC or the fuses.
- ifliegen_handoff.py (QEMU): all 8 packages, registers at U-Boot's entry: only the listed ones differ. `--boot`: U-Boot's
  prompt answers `bdinfo` on all 8, also with `--no-tfa` and with IPL_CUST (`--chain`). SPI NAND to the prompt on ssc034a.
- Mutations caught: synthesizer, DDR delay, fuse field, resume delay, slot tie.
- Not covered: USB beyond the store's own checks, a real RTOS or OP-TEE.
- Shared eMMC driver, found by its own check: host register 0x37 is 0 at the vendor and left alone by ours, 16 of 16 runs.
- **A chain test with one part's image is not enough**: CHAIN_CUST failed on SSC034B only, since share() passed on the placeholder
  flash record; the 34A image has a real one.

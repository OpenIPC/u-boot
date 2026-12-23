# iford: SSC029A, SSC029B, SSC029C (two cores, code runs as ARMv7)

Read ifado.md first: same "IMG_LD" framework, headers, flash tables, signatures. Only what differs is here.
Not tested on silicon: everything below comes from the vendor's code, Unicorn and QEMU.

## Images
openipl-vendor/iford has 68 IPLs and 48 IPL_CUSTs, all different. OpenIPC ships:

| part | IPL + IPL_CUST | DRAM | ours |
|---|---|---|---|
| ssc029a | b222a272 + d5b90ffe; NAND 3ea9da4a + 26648735 + OP-TEE | DDR4 | DRAM=4 |
| ssc029b | 2e28526e + d5b90ffe | DDR3-2133, BGA | default |
| ssc029c | 43e90d65 + 5f4bf34b | DDR3-1333, QFN128 | default |
| iford-lpddr4x (no part of OpenIPC) | 67a147c3 | LPDDR4X | DRAM=5 |

Header mark 4, CRC-16; IPL at 0xA0000000, slot 0xE000. IPL_CUST at 0x22400000, **in the dual-OS builds at 0x21F00000**.

### One image for all parts?
Only for DDR3. The strap 101E.48 & 0x7F tells BGA from QFN128 and NTC from Winbond DRAM, and ssc029b and ssc029c are byte for
byte the same image. DDR4 and LPDDR4X builds never look at the strap to pick the DRAM type, and no other register tells
it, so ssc029a needs its own (`SOC_CONFIG_ssc029a := DRAM=4`).

| strap | package | DRAM |
|---|---|---|
| 10 11 14 15 30 31 50 51 54 55 | BGA1 | NTC DDR3-2133 |
| 18 19 1C 1D 34 35 58 59 5C 5D | BGA1 | Winbond DDR3-2133 |
| 00 05 | QFN128 | NTC DDR3-1333 (QFN128_2133=1: 2133) |
| 01 04 | QFN128 | Winbond, same |

The vendor's QFN128 and BGA builds refuse each other's straps; ours takes all 24.

## What differs between the 68 IPL builds
**There is exactly one register stream and one training per DRAM type** (DDR3-2133, DDR3-1333, DDR4, LPDDR4X) in all builds.
The rest is assembled from parts:

| what | builds | effect |
|---|---|---|
| MIU_MEMAUTOK | 57 | DRAM training. Without it (some DDR4 dual-OS, eMMC, SD, USB) the table values stay |
| BIST | 51 | whole-memory test; SSTAR_BIST_ENABLE=n and aov have none. Ours: BIST=0 |
| resume | 52 | back to a suspended Linux. RESUME=1 |
| overdrive | 59 | CPU clock and voltage from ENV. OVERDRIVE=1 |
| aov | 9: 0a330e08 a9468276 f4013126 5e9758c3 8e7216d1 a9cbfe96 361b45ac e6a41cfb 32eb1280 | MIU PLL at 300 MHz or more, unless waking. AOV=1 |
| slot_select | 5e9758c3 780da33f 7addff10 ae5215c1 | A/B slots. AB_SLOTS=1 |
| SSTAR_BCB | 13 | the LPDDR4X values are a blob of its own (one for all 13), equal to our table |
| BOOT_GPIO | dual-OS | pin 103E.08 low: U-Boot instead of the two systems. FAST_BOOT_ESCAPE=2 |
| eMMC, USB | | do not write 103C.60 = 80 and the NOR clocks 1007.1A/34, 1015.2C, 100C.48. SD lacks only the clocks |
| dual-OS | | `late` has 003F.60 = 0 and 001D.00-06 = 0 0 064B 0 0 0 0 |
| PM_RTOS + PSRAM | 3ca9187a ecaeb21a e36d03c2 (DDR3), 2f6b208a f09ed3d0 (LPDDR4X) | the DDR3 ones make about 1100 register accesses more before DRAM |
| load_ott, save_ott | dd5476d7 (LPDDR4X, NAND dual-OS) | by their names and place, training results kept in flash |

### Four monitors
| sum of the code | builds | |
|---|---|---|
| a81f831b | 27 | plain. The one ours does the same as |
| fdb942a3 | 9 | enters OP-TEE first. OPTEE=1 |
| 907d30ed | 27 | dual-OS, aov, RTOS: the second core goes to the secure or the normal world by its flag. FAST_BOOT |
| c12d70b7 | 5 | nand_dualos_hyp: HCR = 0, HSCTLR = 30C50830, SCR.HCE, next stage in HYP mode. Not ported |

## Boot chain
Boot ROM -> IPL (SRAM) -> monitor 0x20000400 -> next stage in the **non-secure world, SVC** (CPSR 1D3, r0-r3 = 0).
The monitor sets up the GIC (GICv3, 0x16000000/0x16040000), CNTFRQ = 6 MHz, CNTVOFF, NSACR and CPACR, gives the SRAM away
(1121.37/38 as on ifado) and releases the second core.

**Second core.** The ROM holds it until 1020.16 = 0xBEEF, address in 1020.13/14. It then runs the same monitor: wakes its
redistributor, clears its two bits in 1020.15 and waits there. Bit 2N: go, to the address in 1020.13/14; bit 2N + 1: in the
normal world. The kernel starts it that way, there is no PSCI. The plain monitor always takes the normal world.

Notes confirmed or corrected:
- NOR controller: FSP bank 100D, QSPI 100E. Confirmed.
- BDMA: 1002.02 = 0x4035 to read, 0x2B40 to the FSP. **The 0x2B41 of the earlier notes is in no image.**
- "The IPL wipes all of DRAM": yes, BIST fills it with 0x5AA5, at most 1 GiB. Nothing survives, but for a resume.
- 1018.1F = 0x9D only if 101F.30 bit 9 is 0. The monitor looks at 1023.30 bit 9.
- Boot times for the kernel at 0x20002000.
- SHM 0x22440000: magic, count, next, end; blocks "REC." +0x90, "CISB" +0x5D0, "ENVB" +0x15D0, "ENVF" +0x2610, "MIUA" +0x3610,
  "IMG." +0x3640. IPL_CUST needs them: share(), for CHAIN_CUST.

NOR: IPL 0, flash record 0xE000 (+0x100), partitions 0xF000, chip list 0x10000-0x18000 (26 records), IPL_CUST 0x18000, UBOOT
0x1F000, ENV 0x5F000, KERNEL 0x60000. The tables are looked for behind the IPL's size rounded up.
NAND (OpenIPC): CIS in block 0, its table at 0x800: IPL 0x20000, IPL_CUST 0x2E800, OPTEE 0x36800, UBOOT 0x8B800, ENV 0xC0000, UBI.

## DRAM
- Order: early, ddr, misc, trim, pll, size, autok, bist, arbiter, late.
- DDR3 has no eye training; DDR4 and LPDDR4X have, in software. Nothing of infinity7 or pioneer5 fits. Written new:
  train.c (test engines, write and read eyes, gates, Vref, mask bits, MR6) and train_lp4.c (receiver calibration, CA and CS
  training, MR12/14, strobes, gates, the DQS oscillator).
- Tables are streams of 16-bit words (ddr.h), one per type. COLD(...) and WARM(...) mark what only a cold start or a resume does.
- Resume: self-refresh stays on, the training runs at 128 MB, no size probe and no BIST, then resume_dram() lets the DRAM
  out of self-refresh.

## Storage hardware
Source from 0038.70 & 0x54BE: 0 or 2 NOR, 20 SD then NOR, 4 NAND, 10 SD then NAND, 88 / 408 eMMC with 8 / 4 bits, 1000 USB, 4000
unknown. Serial: 1004.03 = 0x1C06.
- **NOR clock** by the record's MHz: from 133 synthesizer 1039 = 19FC27 (.34 = 0, .35 = 4, .37 = 2); 108-132: 1038.32 = 8;
  104-107: synthesizer 427627 (.34 = 2); 86-103: 1038.32 = 4; else 0xC. 1015.2A = 4 with the synthesizer, else 0; then |= 0x10;
  100E.47 bit 0 = 0.
- **NAND**: same pads and clocks as NOR (soc_flash_clocks()). 1002.1A/1B are the store's. The synthesizer with the search
  for a read phase (1039.31 bits 0-3, 1039.39 bit 8, 100E.47 bits 4, 5, 7; phases 0-0x44, middle of the first window that
  works) is **only for reads at double data rate** (0xED, 0xEE): from 108 MHz 200000 loop 4, 104: 213B13 loop 4, 86: 1417D0
  loop 2, 80: 159999 loop 2. For spinand.md: this is not needed for 0x6B; and iford never writes bank 0017, 100E.67 = 8000 does that job.
- **SD**: host 1413, card detect 103E.14 bit 0 (low: card). Pads 103C.61, 103E.14-1A; clock 1038.43 bits 2-5 (0x1C slow, 0x18
  fast), bit 6 on, 1133.25 bit 7; power 103E.17 bits 1-2, 003F.01 bits 1-3; 80 ms off, 80 ms on. src/store/slot_iford.c has it.
- **eMMC**: boot partition, IPL then IPL_CUST then U-Boot. **No room for signatures between unsigned images** (emmc.c here).
- **USB**: port 0, UPLL 1420, UTMI 1421, trims 1023 into 1421; src/store/usb.c. QEMU has no stick for this machine.
All of them are connected: NAND=1, SD=1, EMMC=1, USB=1, picked by the strap; a card is tried before the flash.

## OP-TEE (OPTEE=1)
Image "OPTE": header of 0x20 bytes, load 0x3FC00000, may be packed in a uImage. The loader opens all guards first (only
if 101F.30 bit 9), loads, sets the guards of the DRAM (1361 writes with OpenIPC's image) and enters OP-TEE in secure SVC with the next stage
in LR. OP-TEE returns to it. The second core goes to OP-TEE too if its flag asks for the secure world.
The vendor halts without the image; ours says so and starts U-Boot, unless signatures are wanted.
Type 4 ("STF^" at +0x560, load 0x27C08000): **not ported**, no such image is around to test with.

## Resume (RESUME=1)
Wanted if not a watchdog reset (0030.02 bit 0) and 0034.42 & FFF0 == CBA0. The kernel leaves at 0x20000000: "SIG_STR\0", entry, 0, 0,
version 1, 5A5A55AA. The IPL clears the last word and enters the entry through the monitor. Bad mark: the RTC's
mark is cleared (100 reads and 99 waits of 100 us a step, 21 rounds), 000E.2E = 0x79, halt.

## A/B slots (AB_SLOTS=1 FLASH_TABLE_UPDATE=1)
ENV and ENV1 as on ifliegen. But **here the slot picks what is loaded**: slot 0 the active copy of IPL_CUST and UBOOT, any other
the copy named as its backup.

## Overdrive (OVERDRIVE=1)
`overdrive=0/1/2` in ENV: 600, 1000, 1000 MHz (synthesizer 5C28F6, 374BC6) and voltages from tables, by package (strap bits
4-5) and corner (101F.0B & 0x3FF, fast from 243). Core voltage 0014.71 (and .73, 003F.64), CPU voltage 0015.11 (and .7F, 000E.74).
Code: 0x30 + n above 900 mV, 0x20 + n below, 10 mV a step.

## AOV (AOV=1)
"Always on video": the camera sleeps with the DRAM in self-refresh and wakes for single pictures. In the first stage it is one
rule: MIU PLL not under 300 MHz, but as fused when waking. Waking means the RTC's mark, or 0034.41 = BEEF and the
RTC's counter due, or the pin 103E.08. Not ported: the BEEF way (0034.01, .16, .18, .1A). Nothing here writes that mark, so it
could not be checked.

## Dual-OS, RTOS (FAST_BOOT=1, 2, 3)
Read from a2b608c1 + a16a6e25, 49402df6 + 598e8059, 63b55a21 + f0d702cf and run in QEMU. IPL_CUST does:
1. BOOT_GPIO builds: pin 103E.08 low, others: Enter or `u` within bootdelay seconds (20 ms if 0): load UBOOT and start it.
2. RTOS (a uImage, to its load address). ATAGs at entry - 0x8000 with `bootargs_rtos`.
3. MISC_RTOS to `rtosrd_addr`, `rtosrd_size` bytes, both words of `bootargs_rtos` (not with LOAD_RTOS_RAMFS=n).
4. `rtos_master=N`, not 0: core N gets the RTOS's entry through 1020.13-15, **in the secure world**. Without the word N is 3: no
   core at all.
5. WAIT_RTOS_FLASH_ACCESS: waits until the RTOS has set bit 0 of 1020.15. RTOS_WAIT=1.
6. KERNEL, RAMDISK (uImages; a missing RAMDISK halts), ATAGs at 0x20000000 with `bootargs`, cut off at 950 characters:
   the monitor is at 0x20000400.
7. Linux on the first core: monitor mode switched to the normal world, r1 = 0x572, r2 = 0x20000000. With rtos_master=0 the
   first core enters the RTOS (secure SVC) and that has to start Linux.
The RTOS alone (nor_pure_rtos): 1, 2, then the RTOS in the first core, secure.
Ours: systems.c, with infinity6c's fastboot.c for the environment and the headers. Differences at the end.

Not ported, and why:
- **nand_dualos_hyp** (140f5086 312f625a 80ed3bdf 9008f3ea a4a63fa7): the partition VMM, by its name a hypervisor, started in HYP mode
  beside OP-TEE. Needs the vendor's images of both and of its guests.
- **PM_RTOS, PSRAM, EARLYINIT**: loads the partitions PMRTOS and EARLYINIT, it seems for the always-on core. Not worked out further: no
  image to run and no model of that core.
- **load_ott, save_ott**: one build, and all its DRAM values are the common ones; not worked out further.
- **Dual-OS on NAND**: the loader is the same, FAST_BOOT=3 NAND=1 builds, but was not run.

## Vendor functions
IPL, addresses of 2e28526e:

| what | where | status |
|---|---|---|
| start, bss, ACTLR.SMP; MMU, caches | 0000-00bc ab34-ad1c | done: start.S, cpu.S |
| division, memcpy, memcmp, memset, strcmp | 0b24 2604 8a44 add0-b2a0 | shared libc.c |
| printf, putc | 0584 0bac 0c6c 1bac 26e8-2856 2d40 | own print, console.c |
| banner, step runner, halt | 00d0 3e88 5e96 | done: init.c, C calls |
| heap, SHM, reserved ranges, records, MIUA block | 0cac 28a0-2a74 2ab8 3a1c-3ad8 3c28 3c48 3d5c 3e38 653c 261c 0ca0 | not needed; share() makes what IPL_CUST reads, log.c the times |
| UART start; receive of an image | 0598; 8b2c 3b4c | done: uart_init(); option UART_LOAD |
| GIC | 637c | done: gic.c |
| fuses | 0684 1118 6e08-6e54 | done: efuse(); key type in auth.c |
| boot reason | 612c | done: RESET_CAUSE, resume_wanted() |
| clocks; region check | 61a0 1834 0b44 | done: soc_clocks_init(), cpu_pll(); checks are DISABLED_HALT |
| flash pads, clock, synthesizer | 0928 09e8 19fc 89f4 | done: soc_flash_clocks(), soc_nor_clock() |
| read phase search for DTR | 0a5c 1a0c | not ported: those chips are read at single rate |
| FSP, QSPI, BDMA | 0788-07c0 1bca 1f7c 2d58-300c 8a28 8a78-8b1a | done: nor.c |
| flash commands, status, erase, program | 1c44 1e74-1f10 3504-38e8 | done: nor.c |
| NOR start, record, chip list, unlock, quad, SFDP | 3820 3988 3bd8 a500 1c8c 1cb0 | done; rewriting is FLASH_TABLE_UPDATE. SFDP's changes of a record: not ported |
| partitions | 1cd0-1de8 342c 3498 0ab8 | shared parts_cis.c |
| serial flash and image drivers' tables | 1c08 1c2c 1c6c 7460 | not needed: struct store |
| environment | 3db0 3eb4 3f18 3abc | overdrive.c, slots.c, systems.c |
| overdrive | 3fd0 2ad8 | option OVERDRIVE |
| DRAM early, misc, trim, pll, size, restart, BIST | 10c8 20e0 0d44-0da8 2b44 2ca4 4204 4254 4274 42c4 | done: ddr.c |
| DRAM setup, 4 lists (NTC, Winbond; each cold and resume) | 42f0 49d0 50a4 5788 5e64-5f1a | done: ddr3.c; ddr4.c, lpddr4x.c for the others |
| training (DDR4, LPDDR4X; in DDR3 builds unused) | 6e74-7778 77b8-8910 8b5c-935c | done: train.c, train_lp4.c |
| analog trims, USB PHY, late | 119c 1174 0b68 18c0 | done: soc_analog_trim(), soc_pm_clocks() |
| resume | 5f4c | option RESUME |
| loader, image types, jump | 1b04 1b58 24fc 0674 3cf4 66b4 a2cc | done: load.c, uimage.c, cust.c, flash.c |
| SHA-256, RSA, PSS, AES | 0112-0528 1880-18b0 657c-669c a370 0cec | option AUTH |
| monitor: hand-off, second core | b680-b8c8 b864-baf8 be70 | done: handoff.S, smp.c, gic.c |
| monitor: fuse service (SMC 0x82000300) | bba4-be24 | option EFUSE_SERVICE |
| monitor: 0x8200FF01 | b900 | not ported: names the vendor's monitor, no caller |
| empty or not called | 0b20 1110 1114 00bc | not ported |

IPL_CUST, addresses of d5b90ffe's build (cust of 2e28526e). No SoC init. The first part repeats the IPL's functions:

| what | where | status |
|---|---|---|
| start, printf, heap, SHM, records | 0090 0670 0684 0efe 0fbe 14dc 1edc-20ec 3bd4 32fc-3530 3604 | not needed |
| RSA, SHA, AES engine | 00d2-0614 158c-17d4 3a3c 4fa4-51c0 | option AUTH |
| serial receive | 1c54 368c | option UART_LOAD |
| FSP, QSPI, BDMA, NOR start and tables | 06b0-0e48 19d0-1a80 230c-2ed4 3c14 42a8 | nor.c |
| BDMA through the XZ hardware (bank 11D7) | 1bd4 2220 2f68 3714 | not ported: xz/ unpacks in software |
| XZ in software | 102c-1198 143a 14b2 1c84 42e4-4e84 | shared xz/ |
| environment | 354c 3a20 | overdrive.c, slots.c, systems.c |
| load U-Boot, sbot, jump | 1d20-1dc8 2160 51d8 | done: uimage.c, load.c |
| caches, MMU, memcpy | 0eb6 0eda 59cc-614c | shared |

Only in others: SPI NAND (spinand.c), SD and FAT (sdmmc.c, fat.c), eMMC (emmc.c), USB (usb.c), OP-TEE's guards (tee.c), the dual-OS
loader (systems.c), DUAL_ENV (5 bytes in front of the data: ENV_DUAL=1), NAND slots (their environment is written by
functions spinand.c does not have: not ported), AUTOK_DBG (prints of the training: not ported).

## Files that shadow shared ones, and what to merge
| file | from | what the shared one lacks |
|---|---|---|
| console.c | ifado by vpath | generic timer (SOC_ARCH_TIMER) |
| start.S | ifado by vpath | SOC_SMC_SERVICE, SOC_CPU_MODE. It includes soc.h by name: iford adds `-include src/soc/iford/soc.h` |
| uimage.c | ifado by vpath | "sbot", load address = entry |
| cust.c | ifado by vpath | SOC_CUST_ADDR; the room for SOC_AUTH_SIG in the read length |
| nor.c | ifliegen by vpath (it includes ifado's) | NRIF records; erase and program for others (nor_write()); no DTR and no SFDP |
| auth.c | ifliegen by vpath | SOC_KEY_FUSE, SOC_KEY_RSA4096, SOC_RSA_SIG/EXP/KEY/OUT: with these macros one file does ifado, iford and ifliegen |
| emmc.c | here, includes the shared one | the gap for a signature only if auth_wanted() |
| slots.c | here, includes ifliegen's | - |
| systems.c | here, includes infinity6c's fastboot.c | - |
| ipl.ld | here | .monitor, as ifado |

## On purpose different
- The second stage is skipped: IPL -> monitor -> U-Boot. CHAIN_CUST=1 starts IPL_CUST as the vendor does.
- BIST failing twice halts; the vendor goes on. No alias found in the size probe: restart and retry, then halt.
- Fills, polls and the hand-off's waits have a limit.
- NOR is started after the DRAM. The record in flash is not rewritten unless FLASH_TABLE_UPDATE=1, then as it is in the list: the
  vendor saves it with its tuned phase and with zeros behind it.
- NOR and NAND chips that would be read at double data rate are read at single rate (0x6B).
- DDR4 training. Not copied: write shift gives all bits one bit's phase; clamp of the mask bits; a HOLD bit left set; **the last MR6
  write clears bit 3 instead of 7, the vendor's DRAM stays in Vref training mode**.
- LPDDR4X training. Not copied: old Vref in 1613.10 in the restart; the late bit of a CA lane loses its coarse step; the range
  of MR12; the clamp of the receiver offset. Kept, as it changes nothing: the DQS oscillator's old count (1648.14) is
  cleared before it is read, so the shift for it never happens.
- MVBAR is set on the second core too. The GIC is set up once, not twice.
- Overdrive after DRAM, not before.
- Signatures: the vendor's loop for PSS with RSA-4096 never ends; ours works.
- A/B: if the slot's U-Boot is bad, the other copy is tried; a flash without a valid environment is left alone.
- FAST_BOOT. A bad KERNEL goes on to U-Boot; a missing RAMDISK is only reported; CRCs are checked; images may not overlap each other or
  the loader's buffers (0x23900000-0x23F20000). Linux is entered in SVC with r0 = 0, the vendor leaves SCR in r0. Without `rtos_master` the RTOS gets the
  second core. The vendor reads `rtos_master=0` as the next number in the line if one follows: 0 works only as the last word there.

## Options and sizes (slot 57344 bytes)
| build | ssc029b, c | ssc029a | iford-lpddr4x |
|---|---|---|---|
| default | 19088 | 24608 | 30048 |
| `make everything` | 25200 | 30720 | 36160 |
| `make nochain` | 24496 | 30016 | 35456 |

Alone on ssc029b: NAND 23648, SD 22880, EMMC 20848, USB 22064, OPTEE 20592, RESUME 20192, OVERDRIVE 19728, AOV 19136, FAST_BOOT=1 21200,
FAST_BOOT=3 21920. All stores, OPTEE, RESUME, AB_SLOTS, OVERDRIVE: 37136, on iford-lpddr4x 48080. AB_SLOTS needs FLASH_TABLE_UPDATE.
FAST_BOOT and OPTEE exclude each other. With signatures fused on, FAST_BOOT does nothing.

## Checks
- **iford_builds.py**, vendor and ours, register writes in order and delays, all packages, random fuses, reset values, sizes, eyes and
  dead DRAM: 348 runs, 5422619 events, 39 with
  dead DRAM, 0 mismatches (DDR3 BGA 120, QFN128 48, aov 48, DDR4 72, LPDDR4X 60).
- the same with --resume: 100 runs, 616742 events, 0 mismatches; a damaged mark: 12 sequences, 0 differ. QEMU: resumes into a small program.
- iford_bootcheck.py, reset to U-Boot in Unicorn: 102 boots, 26 chip records, 0 differ.
- iford_systems.py (QEMU): 6 starts of a small program as Linux and RTOS against three vendor pairs, 8 of our own; 0 failed.
- iford_second.py (Unicorn): the second core in the monitor, both monitors, both worlds; 20 coprocessor and 15 bus writes; 0 differ.
  **QEMU starts that core at the mailbox's address itself and runs no monitor on it**, neither the vendor's nor ours.
- iford_handoff.py (QEMU): every register at U-Boot's entry, 4 packages; only the listed differences. Prompt on ssc029a, b, c.
- iford_stores.py (QEMU; eMMC in Unicorn): NAND 3, SD 5, eMMC 3, damaged and missing parts included; 0 failed. The same with FAST_BOOT=1 built in.
- iford_tee.py: OP-TEE's guards, 1361 writes, 0 differ. QEMU: OP-TEE, then U-Boot's prompt, from OpenIPC's NAND image.
- iford_slots.py 43 environments, 35 rewritten, 0 differ, slots 0-2 load the same copy as the vendor; iford_overdrive.py 30 starts, 0 differ; iford_auth.py 64 signed, encrypted or damaged boots, 0 differ (the engine models are ours); iford_otp.py 1394 calls, 0 differ.
- Mutations: 11 of 13 kinds in tables, delays and the training found; in resume.c 5 of 5; in handoff.S and smp.c 3 of 3. Not found: two
  thresholds of the training that the random eyes never reach (LEVEL_MAX 0x31, CA window 5/4). Coverage of train.c: 583 lines, 16
  not reached.
- Not covered: silicon; USB in the full chain; a real RTOS; the dual-OS way from NAND; NAND at double rate.

## Worth keeping
- **The second core's address in 1020.13/14 must stay until the core has read it.** Our hand-off wrote it again for its own start: the
  RTOS then sometimes did not run. It failed 1 or 2 of 14 tests now and then, and 24 of 24 with QEMU pinned to one host core
  (`taskset -c 3`): a good way to find races between the cores. Now the hand-off leaves it alone: 12 of 12.
- **Search for steps by name works for all 68 builds** (ifado_builds.py steps()).
- The monitor may use 0x20000400-0x20001200 (ipl.ld checks it); the kernel's tags end below 0x400.
- Unicorn: see ifado.md on IT blocks. A check that ends at once passes with zero events: every tool here asserts how the vendor's
  run ended and that it wrote something.

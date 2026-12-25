# ifado: SSC373, SSC375, SSC375D (one Cortex-A7)

Vendor images in openipl-vendor/ifado, in pairs:

| short | IPL | IPL_CUST | from | packages (101E.48 & 0x7F) |
|---|---|---|---|---|
| iD | b3aba10d (6d40100, g1952c8f) | 3a59f57d | Dahua | 10 11 14 15 18 19 |
| iT | 1d3e027b | 175367f5 | Tiandy SSC373 | those + 00 04 21 23 25 29 |
| iS | d37e861a | feea987e | SSC375 dump, oldest | same as iT |

Packages: 00 04 10 14 18 DDR2-1333 64 MB; 11 15 19 21 25 29 DDR3-2133 128 MB; 23 DDR3 256 MB.
Bits [5:4]: 1 QFN88, 2 QFN128 by the names in the IPLs; 0 has no name. The strap does not tell SSC373 from SSC375: a
board with a chip marked SSC373 (22 pins a side) has 14, the vendor's IPL prints it as `D-14`. A camera with an SSC375A has 18.
For the packages iD has, its DDR values are the ones of iT. iS has older values: CFG DDR_SET=1.

## The framework ("IMG_LD" loaders: ifado, iford, ifliegen)

### Image and header
- 0x00 branch, 0x04 "IPL_", 0x08 u16 size (<< 4 if byte 0x0E > 4), 0x0B flags (0xFA, 0xFB signed; bits 1-2 give the
  signature's size), 0x0C CRC-16/MODBUS of everything from 0x10, 0x0E version 4, 0x10-0x1F free, `_LPI` at the end:
  header.md.
- A file longer than the size in its header has a signature trailer (0x100 or 0x200 bytes) behind it.
- Entry 0xA0000020: ACTLR.SMP on, sp 0xA00155E0, VBAR to self-loops, CPACR/FPEXC, bss 0xA0010000.., then main.
- main walks a table of steps, `{function | 1, name}` pairs, and halts if one fails. The table with names is plain
  data in the image, so tools/ifado_builds.py finds every step by name in any build (`steps()`): reuse it for iford
  and ifliegen. The step for DRAM has its own table, `{name, function | 1}`.
- Delays are CNTPCT at **6 MHz**, not the 12 MHz PIU timer (0030.10): the PIU timer is not even started. In
  compare.py: VENDOR_DELAYS = {address: 2}. In our code: SOC_ARCH_TIMER in soc.h and the changed console.c.

### Steps (iD order)
reserved_ipl_memory, retelling_part_name_tag, ipl_heap_init, crc32_init, ipl_shmem_init, plat_set_boot_reason,
record_init, plat_all_clk_early_init, ipl_fsp_qspi_init, rtc_clk_init, drv_uart_init, drv_miu_init {early, ddr, misc,
trim, pll, size, bist, arbiter, late}, plat_ipl_plat_init, check_set_disabled_func, ipl_heap_reinit, shmem_relocate,
image_buf_init, drv_emac_section_config, sstar_spinor_initcall, ipl_boot_next_os.

iT adds drv_gpio_section_config after the UART, hw_watchdog_init and drv_bach_init after DRAM. iS has a different
order (boot reason first; clocks after the flash's) and no retelling, EMAC or watchdog.

### Memory
- Before DRAM: heap 0xA00125E0, "SHM." 0xA00105E0 (0x2000 bytes). After: heap 0x23D00000-0x23DF0000, SHM
  0x22440000-0x23300000 with an 8 MB image buffer. IPL_CUST at 0x22400000, monitor at 0x20000400.
- SHM is a list of tagged blocks that IPL_CUST looks up: boot reason, records ("REC."), partition table, flash record.
  Only the vendor's own next stage reads it. U-Boot and the kernel read the boot times in IMI + 0xF000
  (RECORD_IPL_ADDR), which openipl writes with log.c. iford and ifliegen kernels have RECORD_IPL_ADDR 0x20002000
  (DRAM) instead: log.c needs that address there.

### Flash tables ("CIS")
At the IPL's size rounded up to 0x1000: 0x8000 with iD, 0x9000 with iT; the offsets below are for 0x8000.
- 0x8000: flash record "NRIF" at +0x100, 0x300 bytes: magic, CRC-32 (zlib) of +8..+0x300, then infinity6c's 0x140
  record moved by -8 (ID length +8, ID +9, MHz +0x18, size +0x24, flags +0x2C, status queries +0x34, bits to clear
  +0x84, quad +0xD4, read command +0xF8, program +0x108), names at +0x118 (16) and +0x128 (32).
- 0x9000: partitions "SSTARSEMICIS0001" (PNI), checksum = sum of bytes from +0x14; same 32-byte records as before.
- 0xA000...: list of "NRIB"/"NRIF" records every 0x400 for other chips. If the active one is not for the chip found,
  the vendor searches the list and **rewrites the active record** (erase + program): our FLASH_TABLE_UPDATE.
- A NOR that neither the active record nor the list has stops the vendor's IPL ("NOR NoMatch nri", "Fail ld
  IPL_CUST:-5"). openipl goes on with a plain fast read.
- The scan starts at the IPL's size rounded up to 0x1000 and goes in steps of 0x800 up to 0x40000.

### Loading, signing
- "IMG_LD" reads 0x580 bytes of header first, then all; for IPL_CUST to 0x22400000, for U-Boot to SHM, then XZ to
  0x23E00000. **U-Boot's uImage has load = entry = 0x23E00000 and is XZ**, so the packed data must go elsewhere:
  uimage.c changed (`at == to`).
- Checked if 0038.70 bit 0 (fuse) is set or the running image's flag is 0xFA/0xFB. 0022.70 bit 15: RSA-4096 with
  0x200-byte keys and signatures, else RSA-2048. Exponent 65537. Engine: bank 0x1122 as on infinity6c.
- The signature is either 00 01 FF.. 00 + digest (**no DigestInfo**), or RSA-PSS (SHA-256, MGF1, any salt length).
- Keys are big-endian moduli inside the images: IPL at size - 0x10 - keylen, IPL_CUST at size - keylen (nothing behind
  it). First word 0: use the fused key. IPL_CUST: digest of `size` bytes, signature right behind.
- **Proof that this is the scheme: Dahua's IPL and IPL_CUST carry valid signatures**
  that verify with the public key in the IPL. The headers' flags are 0, so nobody checks them.
- Signed U-Boot: a uImage called "sbot" whose payload is [real uImage, padded to 16] [32 bytes "SSTARSBT" if
  encrypted] [signature] [32 zero bytes if not encrypted]. The digest covers the payload up to the signature.
- **A chip with the secure boot fuse set**: the mask ROM checks the IPL first, against the key in the fuses, so an
  unsigned loader most likely never starts. The SDK's guide for Iford says the ROM then prints `AUTH ERR`, maybe at
  38400 or 57600 baud. That is not tried on a chip. Our images
  cannot help there: U-Boot has no signature of the board maker's. Look before writing the flash: bit 0 of
  `0x1F0071C0` (0038.70) is 1 on such a chip, `md.w 1f0071c0 1` in a U-Boot or `devmem 0x1F0071C0 16` in Linux.
  If openipl does run on one, from a card for instance, it says "Fuses: secure boot is on" and goes on.
- Boot source, 0038.70: bit 5 NOR, bit 4 "NOR, skip SD", bit 2 SPI NAND, bit 3 "SPI NAND, skip SD", bit 12 USB (the
  vendor's kernel for this die). So the mask ROM has a card as a source; what a board is strapped to and the name of the
  file there are not known (`IPL` on the SSC335DE).
- "SSTARSBT" block: +0x0A key slot, +0x0B bit 0 encrypted, bits 1-2 mode (0 ECB, 1 CTR, 2 CBC), +0x10 IV. The AES
  key is in the fuses: slots 1-8 AES-128, 9-12 AES-256. The inner uImage's 64-byte header stays plain.
- Vendor bugs: PSS with a 4096-bit key never ends (8-bit counter over 479 bytes); each digest is also written to
  address 0.

### The monitor and the hand-off
- The IPL copies a small secure monitor (0x8A0 bytes, the same in all three images) to 0x20000400 and enters the next
  stage through it: monitor mode, CNTVOFF 0, NSACR, CPACR, MVBAR 0x20000600, then **IMI_TOP 1121.37: set bit 2, wait
  for 1121.38 == 3, clear bit 2, set bit 1. This gives the SRAM at 0xA0000000 away: nothing may run from or keep a
  stack in IMI after it.** Then 11FE.21 = 1, 101E.22 = 0xFFFE, 1122.00 = 0x9D, and SVC mode to the entry.
- So our last code runs from 0x20000400 too (handoff.S, section .monitor of ifado/ipl.ld).
- SMC 0x82000300: r1 = 1 write, 2 read; r2 = field << 24 | byte; r3 = value; r4 = where the answer goes (u16 status,
  u16 length, data). OTP bank 0x0021, same access and fields as infinity6c (field 0 at 0xFD, 1 at 0xF9). A write to a
  field of 4 bytes or more always writes 4. 0x8200FF01 returns a UID; other numbers -1. Nobody in our dumps calls it.
- MMU and D-cache are on when the vendor enters U-Boot (SCTLR 0xC5107D, table 0x20004000). U-Boot switches both off in
  start.S: at its prompt SCTLR is the same after both loaders but for the branch prediction bit.

### IPL_CUST
No SoC init in any of the three: flash ID, SPI clock 000E.20, transfers, L3 flush (1022.05 = 0x10, 0x11: bit 4 is
new against infinity6c). Checked by running all three pairs to U-Boot. It needs the "SHM." block at 0x22440000 with
tags "BSIC" (0x800 flash record + 0x800 partitions), "REC." and an image buffer: flash.c share() builds a small one
for CHAIN_CUST=1. Without it: "SHM:not initial, initcall fail".

### Hints for iford and ifliegen
- Copy handoff.S and ipl.ld if their IPL also gives IMI away; check 1121.37/38 first.
- Shadowed files that carry over: console.c (generic timer), nor.c (SOC_NOR_NRI, SOC_QSPI_HOLD), uimage.c (sbot,
  load == entry), cust.c (SOC_CUST_ADDR), auth.c, start.S (SOC_SMC_SERVICE).
- tools/ifado_builds.py steps() cuts any build into its named steps; ORDER and BUILDS are what changes.
- tools/profiles/ifado.py step(): **Unicorn 2.1 keeps the state of a finished IT block and can skip the first
  instructions of the next function.** It shows as one wrong register now and then. The step() there clears it.
- CNTPCT runs on wall clock in Unicorn: skip the delays by hook, and timeouts can fire on a loaded machine.

## Vendor functions (addresses of iD)

| what | where | status |
|---|---|---|
| start, bss, CPACR, FPEXC, ACTLR.SMP | a0000020-a0 | done: shared start.S, smp_on() |
| VBAR to self-loops (iD, iT) | | not ported: loops only |
| initcall runner, heap, SHM, REC, reserved ranges | a0005bb0 a000517c a0002460 a0002500 a0002594 a0002634 a0002108 | not needed: C calls; boot times by log.c; share() for IPL_CUST |
| retelling (1004.0E/0F) | a0000944 | done: soc_publish_part() |
| boot reason | a00037a4 | done: RESET_CAUSE |
| clocks early, flash, RTC | a00037f4 a0001868 a0000aa0 | done |
| UART init, putc, printf | a0001204 a0002016 a0002448 | done / shared |
| GPIO table of the board maker (iT, iS) | iT a0000944 | option GPIO_TABLE |
| DRAM: early, ddr, misc, trim, pll, size, bist, arbiter, restart | a00012e0 a00038cc a0001340 a0001308 a0002298 a0004ebc a0004fa4 a0001368 a0004e6c | done, 12 packages; iS values DDR_SET=1 |
| watchdog 120 s (iT) | iT a0000dcc | option WATCHDOG=seconds |
| audio codec bits (iT, iS) | iT a0000a78 | option AUDIO_INIT |
| analog trims from fuses | a0001bf0 a0001498 | done |
| disabled function, region check | a0002710, in clocks | option DISABLED_HALT |
| EMAC section 1511.00 bit 0 | a00011b8 | done, always |
| FSP, QSPI, BDMA, status, erase, program | a00027d0-a0003100 | done, nor.c |
| NOR init, record scan, list, unlock, quad, status queries | a0003268 a00031c8 | done; rewriting is FLASH_TABLE_UPDATE |
| 4-byte address mode (0xB7) of a record | a00031c8 | not ported: no record asks for it, the upper half goes through 0xC5 |
| partitions | a0002dac | shared parts_cis.c |
| image parser, loader, copies | a00019b0 a0001a04 a0001a58 a00053f0 | done, uimage.c, cust.c, load.c |
| "OPTE" (OP-TEE) and 0x27C08000 image types | a0001a58 types 3, 4 | not ported: no U-Boot, the loader ends at U-Boot |
| SHA-256, RSA, PSS, AES | a0004fd0 a0000242 a0000118 a00053f0 | option AUTH |
| MMU on/off, caches | a0005c60 a0005da4 a0005ddc a0005e48 | shared cpu.S |
| monitor: hand-off | a0005efc-a000679c | done, handoff.S |
| monitor: fuse SMC | | option EFUSE_SERVICE |
| monitor: UID SMC 0x8200FF01 | | not ported: names the vendor's monitor, no caller |
| serial, NAND, USB source flags | a00053f0 | no handler in these builds; serial is our own (UART_LOAD), SPI NAND is option NAND, USB stops with a message |
| IPL_CUST: XZ, header, verify, jump | | shared uimage.c + auth.c |

## Differences between the builds
- iS against iT/iD: DDR values (DDR_SET), other step order, no 1004.0E/0F, no EMAC bit, no watchdog.
- iT, iS: BIST range is all of DRAM, so the boot counter and ramoops do not survive a reset; iD spares the last 3 MB, so do we (U-Boot and Linux keep data there).
- Only iT leaves a watchdog of 120 s on.

## On purpose different
- U-Boot is entered with MMU and D-cache off; VBAR is 0 and not in IPL_CUST.
- Second BIST failure: 000E.2E = 0x79 as the vendor, then we stop; the vendor goes on with broken DRAM.
- The third delay of the DRAM restart gets the register left over from the second in the vendor code: we wait 500 us.
- Unknown package: we stop with a message, the vendor loops.
- No good U-Boot in the flash: the vendor's IPL_CUST reports `XZ_DATA_ERROR` and jumps to what it has. We check the
  CRC first, look for `UBOOT` or `IPL` on an SD card (SD=1), then wait for a uImage on the serial line.
- No training exists to compare (one strap, 18, has run on a board): the vendor's DDR set-up is a fixed table per package, ours has the same values in the
  same order with the same delays. What a board can still get wrong is the package strap and the DRAM die inside.
- Status fields whose record names no register to read (XM25QH64C, XM25QH128C, NM25Q128, W25Q64J and more): the vendor
  does not unlock them and writes the quad bit over the whole register. We read the register the write command
  belongs to, clear the lock bits and keep the rest.
- BDMA pattern registers 1002.0A-10 are not zeroed; they matter only to modes nobody uses.
- Polls of the monitor and the QSPI controller have a limit.

## Where a start stopped, by the last line
| last line | where |
|---|---|
| `E:CDSPI HDR ERR` | the mask ROM found no header it takes: the image is not at 0, not whole, or its form is wrong (header.md) |
| `AUTH ERR` | the mask ROM wants a signature: secure boot fuse |
| nothing | the wrong UART or speed, no power, or our code before its first line |
| `Reset: ...` | in the clocks and registers of the DDR set-up; `unknown package [HALT]`: no table for this strap |
| `DDR:   set up, ` | switching the MIU to its PLL |
| `DDR:   set up, PLL on, BIST ` | the hardware BIST; `failed, status xxxx` is 1012.70, twice and we stop |
| `DDR:   ... BIST OK` | our own test through the CPU hung |
| `memtest failed, bits xxxxxxxx` | the data bits that differed: one byte lane, or all for a wrong size or address line |
| `Booting from NOR` | reading the flash tables |
| `NOR ... in the chip list` | reading U-Boot; `send tabs, ...`: the reason is in the lines before |
| `Jumping to U-Boot` | the hand-off, or U-Boot before its banner |

## On silicon
One board, 25 Dec 2026: a camera with an SSC375A, package strap 18, 64 MiB DDR2, NOR c84018 (GD25Q128, its record
asks for the plain fast read 0B, at 54 MHz), our loader and U-Boot alone. Two builds: d8929221 and 7154b7aa.
- Proven there: the mask ROM takes the header (header.md), start at power-on, clocks, UART, the DDR2 values of strap 18
  with BIST and our own test, NOR in one-bit mode, the CRC and unpacking of U-Boot, the hand-off; then U-Boot with its
  environment, OpenIPC's kernel, a DHCP lease and the login. All this from power-on with d8929221.
- Warm start by `reboot` in Linux: twice with each build. With 7154b7aa, written from Linux with `flashcp` and read back
  identical: environment kept, 64 MiB, network, video.
- The data cache around `bootm` (7154b7aa): the kernel starts 7.1 and 6.9 s after `reboot` is typed, with d8929221, which
  has it off, about 27 s (measured once). Linux shutting down is in both times; the unpacking alone was not measured.
- Not tried: 7154b7aa from power-on, U-Boot's `reset`, `run ub`, a start in the cold or many in a row, the other straps,
  DDR3 and 128 MiB, quad reads, SPI NAND, SD, the serial load, signed images.

## Checks in emulation
- compare.py --soc ifado (iD): 60 runs, 562072 events. ifado_builds.py (iD, iT, iS): 366 runs, 3158678 events, 31
  halts on both sides, 30 double BIST failures. No mismatches; writes in order, and delays.
- ifado_bootcheck.py (Unicorn, to U-Boot): iD on package 15 and iT on 00 (`--bond 0x00`), 117 boots each with the 30 NOR
  records of openipc/ifado-nor-flash.txt, 0 differ but for what iT sets up beyond ours (watchdog, audio, end of the BIST).
- ifado_auth.py: 64 signed or encrypted boots, 0 differ (engine models are ours). ifado_otp.py: 864 fuse calls, 0
  differ; it calls the function behind the SMC. The SMC path itself ran only for our monitor, in QEMU.
- ifado_handoff.py (QEMU): packages 15 11 10 14 on ssc375 and 00 04 10 on ssc373, only the listed differences. `--boot`:
  U-Boot's prompt answers `bdinfo` on both machines.
- sd_qemu.py on both machines, SD=1 and SD=2: 28 boots, 0 failed. SPI NAND: OpenIPC's ssc373-nand and ssc375-nand images
  to U-Boot's prompt in QEMU.
- Mutations caught: a DDR value, a delay, the BIST count, a fuse field, a hand-off register, the unlock step.
- Open: what 0017.66/67 and 1022.05 bit 4 mean; whether IMI + 0xF000 still holds the boot times when Linux reads
  them, since the SRAM was given away (the vendor never writes them there).

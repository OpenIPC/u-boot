# SD card, eMMC and USB as boot devices, all families

SD ran on silicon on infinity6b0 (SSC335DE), nothing else did. Vendor images: openipl-vendor.

## Files
| file | what |
|---|---|
| src/include/sdmmc.h, sd_host.h | per-family tables (`sd_slot`, `mmc_slot`), host and FAT interface |
| src/store/sd_host.c | FCIE5 host: job, clear, wait, reset. PIO of commands, DMA of data |
| src/store/sdmmc.c, fat.c | `sd_store`: card start, reads, file UBOOT / IPL_CUST |
| src/store/emmc.c | `emmc_store`, and strong `soc_bootpart_init/read` (weak ones in infinity7/a55) |
| src/store/usb.c | `usb_store`: the ROM's USB session, bulk-only transport, command E8, MD5 |
| src/store/slot_FAMILY.c | the tables |
| tools/sd_*.py, sd_test.c, sd_fat_test.c | checks, see below |

Options in a family: SD, EMMC, USB (all 0 by default). Objects: SD = sdmmc.o fat.o sd_host.o slot_F.o; EMMC = emmc.o sd_host.o
slot_F.o; USB = usb.o. There is no soc_sd_setup(): what would be in it is data in slot_F.c. No hook was renamed.

## What the vendor waits for at a host reset (FCIE_RST, register 3F)
Bit 0 is cleared, the bits below have to rise, bit 0 is set, they have to fall.

| path | mask | seen in |
|---|---|---|
| SD | **0x0E** | infinity3, infinity6, infinity6c, infinity6e, ifliegen, iford (IPL and IPL_CUST), pioneer5 (IPL) |
| eMMC boot mode | **0x0C** | infinity6c, infinity7, ifliegen, iford, pioneer5, infinity6e (IPL_CUST), mercury6 (IPL_CUST) |

It depends on the code path, not the family: pioneer5's IPL holds both. infinity2m, infinity6b0 and mercury6 have no vendor SD loader; 0x0E there.
**A timeout is not fatal in any of them**: SD prints and goes on; eMMC skips the rest of the reset and goes on, both callers ignoring the result
(infinity7: a0003fe0, a00041ca). Only the user-area path of ifliegen and iford looks at it. SD waits up to 100 ms per edge, eMMC 4 ms.

Ours was stricter than the vendor in these places, all changed:
| place | was | is |
|---|---|---|
| reset, eMMC | 0E | 0C |
| reset timeout | device given up | goes on; a dead host fails at the first command |
| CMD12 | a lost answer failed the read | result not looked at, as the vendor |
| R1 of a read | any error bit, also of the command before | only range, alignment, length, ECC, controller, general error (E0380000). The vendor looks at none |
| CMD8 | voltage and pattern | pattern |
| 37 and 63 in eMMC jobs | written 0 | left alone; ifliegen and iford clear 37 before the boot read (vendor) |
Other waits are the vendor's: command 10 ms, data 2 s, DAT0 after CMD7 and CMD12 1 s, SD_STS 3F at the end.

## SD hooks (slot_F.c)
clock: slow is select 7 (300 kHz), fast select 6 (12 MHz). Detect: low with a card. Power: low is on.
| family | host | clock | detect | DDR_MOD | gen | off/on ms | power | mode, pads | source |
|---|---|---|---|---|---|---|---|---|---|
| infinity3 | 1410 | 1038.45 | 000F.47 b2 | 6400 | 0 | 25/20 | 103C.17 | 101E.08 | vendor 03062cb7 |
| infinity6 | 1410 | 1038.45 | 000F.47 b2 | 6400 | 0 | 80/80 | 103C.17 | 101E.08 &~8 \|100, 103C.50-55, 101E.32 | vendor 1c9bd1e4 |
| infinity6b0 | 1413 | 1133.25\|80, 1038.43 | 000F.47 b2 | 6400 | 0 | 80/80 | 103C.17 | 101E.08 &~108 \|4 | GPL driver |
| infinity2m | 1410 | 1133.25\|8, 1038.45 | 000F.47 b2 | 6400 | 0 | 80/80 | 103C.20 | 101E.08 &~200 \|100 | GPL driver |
| infinity6e | 1413 | 1038.43, 1133.25\|80 | 103C.11 b0 | 0 | 2 | 80/80 | 103C.25, 103C.10 | 103C.67/68, 103C.12-17 | vendor 6ea76e68 |
| infinity6c | 1413 | 1038.43, 1133.25\|80 | 103E.06 b0 | 0 | 3 | 80/80 | 103E.34 | 103C.67, 103E.00-05 | vendor bef8a79a |
| pioneer5 | 1413 | as 6c | 103C.0B b0 | 0 | 3 | 80/80 | 103C.0A, 1419.2E | 103C.08=1, 103E.03 | vendor fce823c8 |
| ifliegen | 1413 | 1038.43, 1133.25\|80 | 103E.16 b0 | 1 | 3 | 80/80 | 103E.34 | 103C.61\|11 | vendor 7a4aae69 |
| iford | 1413 | as ifliegen | 103E.14 b0 | 1 | 3 | 80/80 | 003F.01 | 103C.61, 103E.15-1A | vendor 584aa9da |
| ifado | 1413 | 1038.43, 1133.25\|80 | 103E.16 b0 | 2400 | 1 | 50/80 | 103E.34 | 103C.61\|11 &~100, .7A &~1, 103E.0F-14 | vendor U-Boot |
| mercury6 | 1413 | as 6c, 1419.1A=400 | 103E.00 b0 | 6400 | 1 | 80/80 | 103E.78 | 103C.67, 103E.01-06 | GPL driver |
All clear 101E.50 b15. **Board data**: the detect and power pads are the reference boards'. OpenIPC's U-Boot uses 103E.22 for power on infinity6c
and 103E.2C on iford. The `gen` says which extra registers are written: 2 also 63, 3 also 19. All
clear 37: after a start from a card the ROM leaves DMA going to IMI (bit 2), reads then end well and DRAM stays as it was. Seen on an
SSC335DE; the vendor's infinity3 and infinity6 loaders do not clear it. QEMU does not model it for SD, sd_model.py does.
infinity7: no SD loader and no table. ifado: no SD loader; the pads' pull is bit 6 there, not 4.

## eMMC hooks (slot_F.c)
Strap 0038.70 bit 7 = 8 data lines, else 4. "alt": DDR_MOD if the corner bits (101F.40) ask for it. All clear 101E.50 b15.
| family | host | DDR_MOD/alt | func/mode/ctl | CMD0 before the reset | pads 4/8 | clock | stage |
|---|---|---|---|---|---|---|---|
| infinity6c, 408 only | 1410 | 2400/6400 b1 | 1/21/200 | 0 | 103C.61, 103E.0F-14 | 1038.4B=58, 1133.25\|20 | 512 K |
| pioneer5 | 1410 | 2400/6400 b0 | 1/21/200 | 0 | none | as 6c | 512 K |
| infinity7 | **141A** | 2400/6400 b1 | 4/21/200 | 0 | 103C.61=1/4, 1104.4F-59 | 103F.25=58, 1133.25\|20 | 512 K |
| infinity6e, 8/88 | 1413 | 6400 | 4/A1/0 | F0F0F0F0 | 103C.61=9/A, .67, .68 | 1038.43=20 (48 MHz), 1133.25\|80 | 512 K |
| mercury6 | 1410 | 2400 | 4/A1/0 | none | 103C.61=4040/4100, .67, .68 | 1413.30\|10, 1038.45=58, 1133.25\|8 | 512 K |
| ifliegen | 1413 | 2400/6400 b1 | 4/21/200 | F0F0F0F0 | 103C.7A, .61\|1000 / none | 1038.43=D8, **1135**.25\|80 | 768 K |
| iford, 4 lines | 1413 | 2000/6000 b1 | 4/21/200 | F0F0F0F0 | 103C.61=500, 103E.09-0F | 1038.43=D8, 1133.25\|80 | 768 K |
RST_n is host register 0E bits 1 and 0, 5 ms low; infinity6c, infinity7 and iford also hold the pad by GPIO meanwhile. infinity6e has none.
infinity2m, infinity3, infinity6, infinity6b0, ifado: no eMMC loader.

Start: CMD0 with FFFFFFFA puts the card into its alternative boot mode: it streams the boot partition that EXT_CSD[179] enables; no CMD1, no
CSD, no address. The vendor reads one fixed length from 0. CMD0 with 0 ends it (the vendor leaves it running on 6c, p5, i7).
Boot partition (IPLX = IPL + IPL_CUST in one file): IPL, its length at +8; IPL_CUST; then U-Boot, with TF-A or OP-TEE uImages before or after it.
**Between stages is room for a signature only in some builds** (0x100 always on infinity6c/6e/mercury6/7/pioneer5, none for unsigned ifliegen and iford
images, 0x200 with a 4096-bit key): emmc.c looks at 0, 0x100 and 0x200 for a magic. The AUTH_SIG wrappers ifliegen/emmc.c and iford/emmc.c
still work and can be deleted.
User area (CMD1 40FF8080, CMD6, CMD17/18; ifliegen and iford, for KERNEL and RTOS from sector 0x2000 on): described only.

## SD: card and file system
CMD0, 8, 55+41 with 1F8000, 2, 3, 7, 55+51 (SCR, for 4 lines), clock up, 55+6. Vendor FAT: 55AA; types 04 06 0E, 0B 0C, extended 05 0F 85; else
superfloppy; 8.3 names only, attributes &0x27 skip; files UBOOT and IPL_CUST in the root. Ours, without a
UBOOT, takes it from the file IPL at SOC_NOR_UBOOT: a whole NOR image renamed, which the ROM of the SSC335DE accepts. No GPT, exFAT, long names or FAT12.
Straps: 6c 10/20 SD first unless fused off (1023.10 b0, allowed again by 1023.11 b4), 6e &10BE 20/10, i6 (1F001C7C >>10)&19 = 11/18. Post A003.

## USB: a real loader, in the usb/upgrade builds only
infinity6c ipl-f60d3854, iford ipl-617c5862 and siblings, ifliegen ipl-2599abe9 / cust-592389fe: the same code. In every ordinary build strap 1000
prints "Load from USB" and halts. The mask ROM enumerates, loads the IPL and leaves its state (0x148 bytes) in IMI: 6c A0014000, iford A0013000,
ifliegen A001A400. The IPL goes on with the same address and endpoints.
- Device 1B20:0300, high speed, interface 08/06/50, EP 81 and 02, 512 bytes. No strings in the device descriptor.
- Bulk-only transport. SCSI 03, 12 ("GCREADERUPDATER"); 23 and 25 send bytes from behind a table (vendor bug); others: stall, sense 2/3A.
- **E8**, CDB[1] sub-command, CDB[6..9] length, big endian: 1 data to the camera (up to 0x8000), 4 the last data, 5 as 1, 2 status.
- Host: 24 bytes {address, size, MD5} with E8/1; image with E8/1, the last piece with E8/4; E8/2 for 4 bytes until byte 0 is 0D; byte 1: 0 good,
  1 MD5, 4 does not unpack. The address is not used. ifliegen's IPL first takes and drops the rest of the ROM's download, (image + signature) & 3FF bytes.
- 6c's image is a U-Boot uImage. ifliegen's is a set (TF-A, IPL_CUST, U-Boot) cut by the headers' sizes; ours takes the uImage only.
- Registers: MUSB n at 1F284A00 + (n & ~1)*2 + (n & 1). 8A is a gate of SigmaStar's: 4000 before every packet to be received. 86 = 2, 8A = 2000 at
  SET_CONFIGURATION, 86 &= F0, 8A = 0 at a bus reset.
Vendor bugs not copied: a data packet of 30 to 32 bytes is taken for a command and hangs it; a command that arrives together with the end of the
status packet hangs it; it waits for CLEAR_FEATURE without a limit; after a wrong MD5 (6c) it jumps to whatever is at 23E00000.
Ours: 30 s without a command ends it; a bus reset, a class reset or an error drops a half received image; a wrong MD5 waits for another image.
Known hole: a rest of exactly 24 bytes from the ROM's download would be taken for the info block (ifliegen).

## UART builds of ifliegen (ipl-8a3d8700, cust-7f4c545c, strap 4000)
Raw bytes, no framing, checksum or answer: 0x40 bytes of header, then the rest by the header's size (signature included); once per image: TF-A and
IPL_CUST by the IPL, U-Boot by IPL_CUST. Mailbox 1F200804 = length, 1F200808 = index. src/store/uart.c reads the same stream, for one uImage;
a TF-A sent first is not taken.

## Checks
| tool | what | result |
|---|---|---|
| sd_check.py VENDOR | Unicorn: one vendor SD build of each of 7 families up to the first read, random registers | 40 runs, 10481 events, 0 differ; 38 loads, 9 faults, 0 failed |
| sd_emmc_check.py VENDOR | 7 families, both straps, corner bits | 80 runs, 1088 events, 0 differ; 45 loads and faults, 0 failed |
| sd_usb_check.py VENDOR | our loader and 6c's updater against one scripted host | 4 sessions, 0 differ; 13 of ours with faults, 0 failed |
| sd_fat_test.py | native, ASan and UBSan, fragmented and damaged images | 69, 0 failed |
| sd_qemu.py | driver on 11 machines, card and no card | 22, 0 failed |
| sd_qemu.py --machine ssc373,bond=0x00 and ssc375,bond=0x15 | the same as below, SD=1 and SD=2 | 28, 0 failed |
| sd_qemu.py --machine ssc377 | cold boot to U-Boot's prompt, flash erased behind the IPL | 21, 0 failed |
| infinity7_board.py --driver | whole chain with the real driver: infinity7, pioneer5 | 4 runs, 0 differences |
| ifliegen_stores.py, iford_stores.py -k 'eMMC\|SD' | those ports with the changed files | 11 and 5, 0 failed |
In the models, reset bits the vendor does not wait for never come right, and a slow reset is an error. Mutations: 0E for eMMC: 80 of 80 runs differ;
one broken table value in each eMMC family: all 7 found; SD 19 of 23 runs; USB 4 of 4.
The models are ours, made from the vendor's code: they prove the same behaviour, not that the hardware does what they do.
Not covered: eMMC in QEMU (no machine has it), USB on any real device controller, USB start-up of a real ROM session, the reset mask for the three
families without vendor SD code, SDSC under QEMU, card detect polarity of real boards.
Earlier versions of sd_emmc_check.py took "never written" for 0 and hid the writes to 37 and 63; the ifliegen port's own check found it.

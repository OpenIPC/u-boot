# pioneer5: Cortex-A55, one 32-bit DRAM channel, eMMC, PM51

Nothing here was tested on silicon. No QEMU machine either: the evidence is Unicorn, vendor against ours.
The CPU state, the hand-over, the code in infinity7/a55/ and the tool faults found are in infinity7.md; this has what differs.
Images (g380680f, each says PM51=1 and its DRAM): IPL 37fd8edf + IPL_CUST 0347bacd Nanya DDR4-2666 4 Gbit; e33a185c + 26614751 Nanya
2666 8 Gbit; df937bac + 6265667a Nanya 3200 16 Gbit (pkg_BGA19); 10b6e9fe + fce823c8 Samsung 2666 16 Gbit.

## What the chip is
Board names in the device trees: ssc028a, ssc028b, ssz028a, ssz028b with S01A/S01B; no part number, so parts.mk has the family name
plus the DRAM. U-Boot configs exist for 32 bit and 64 bit (`_64_`), text base 0x23E00000. DRAM window as infinity7.
BL31: at 0x120 of the IPL_CUST, 0x7930 bytes, to 0x20FC0000. The word pair at its offset 8 gets the address it then moves to: the end of DRAM
- 0x40000, from the size code 1659.0D, in the high window above 2 GiB. The device trees reserve nothing for it.
**CFG_BL31=2 writes that pair; the default 1 does not**, as it would overwrite code of a TF-A not built for it. The vendor's own BL31 needs 2.

## Boot partition
As infinity7, then PM51: U-Boot's header + 0x40 + size **as it is, not rounded** (+ 0x100 with signatures). 16-byte header: "PM51",
length at +4; the SDK's PM8051.bin is 0x1B0C + 16 bytes. Started by BDMA mode 0640 from header + 0x10 to 0.
Option PM51, off by default: U-Boot needs none of it. Ours also wants the magic.

## eMMC host (bank 1410, 0x1F282000)
As infinity7 but: no pads to set; .0F = 6400 with 101F.40[0]; clock 1038.4B[6:0]; .07 = 1; the device reset is .0E alone;
the boot read goes to 0x22000000. Before eMMC the vendor tries an SD card (bank 1413, detect 103C.0B[0], fuses 1023.10/11, FAT files
IPL_CUST, UBOOT, PM51). Not ported: src/store/sdmmc.c with slot_pioneer5.c is for that.

## Functions of the IPL (addresses of 37fd8edf) and their status
| vendor | what | status |
|---|---|---|
| a0000134 | version line | not ported: ours prints its own |
| a00001a8..a00005a8, a0000748..a00007a8, a0002c60..a0002e1c | RSA, SHA-256 (1122) | option AUTH: shared auth.c |
| a0000688 | flush the L3 bridge | bus.c |
| a00006a0, a00006c0 | copy, boot time stamp | option BOOT_TIMES |
| a0000724 | cache range by address | not needed: ours has the MMU on only while it unpacks |
| a00007c8, a00007dc, a0000a9c | timer, delay, timeout | bus.c |
| a0000814 | latch the RTC | soc.c rtc_latch |
| a0000874, a0000ecc..a0001118, a00019b0..a0001d34 | SD: power, host, reset, clock, request, FAT | shared sdmmc.c, not linked |
| a00008c4..a0000946 | console, halt (a00008ec) | console.c, boot.c |
| a000095c | log2 of a 64-bit size, for 1659.0D | ddr.c soc_ddr_size |
| a0000ac8 | fuse field over two words (1023) | trim.c |
| a0000b28..a0000e08, a0001188, a0001e08 | eMMC host | shared emmc.c |
| a0001148, a0001250..a00012cc | BDMA start, copy, fill | dram.c |
| a0001158 | UART byte in | shared uart.c |
| a0001314 | DRAM size, low and high 16 lines alone | soc_ddr_size |
| a0001e44 | image length, 24 bits | bootpart.c |
| a0001e58 | load the IPL_CUST: SD, eMMC, USB, UART | source.c, bootpart.c |
| a0002e40 | everything else | init.c, soc.c, ddr.c |
| a000511c | eFuse service | option EFUSE_SERVICE |
| a0005260..a000544c, a0005504..a0005748 | caches, memcpy, memset | cpu.c, libc.c |

## Functions of the IPL_CUST (0347bacd)
| vendor | what | status |
|---|---|---|
| 23c00044 | smc #0 | smc.S |
| 23c06724, 23c067a0 | not functions: bytes of the BL31 inside | |
| 23c07aac, 23c07af8..23c07f84, 23c08690..23c086f0, 23c0a940..23c0aafc | version, RSA, SHA-256 | option AUTH |
| 23c07fd8..23c08222, 23c084ae, 23c08e88, 23c09412, 23c0945e, 23c09d9c, 23c09e88 | xz, CRC32 | xz/ |
| 23c094d4 | raw deflate, uImage compression 9 | option INFLATE: shared inflate.c |
| 23c084c8..23c0862a, 23c08710 | flush, stamp, delay, console, halt | as above |
| 23c08640, 23c0873c..23c08988, 23c08f1c..23c092a0 | SD and FAT | shared, not linked |
| 23c089b8..23c08e24, 23c08eb0, 23c09374, 23c09498 | eMMC host | shared emmc.c |
| 23c08e68 | signatures wanted: fuse 0038.70[0] or byte 0x0B of the IPL == FA | auth |
| 23c0ab20, 23c0ac0c | check and load a stage | uimage.c, bootpart.c |
| 23c0bab0 | PM51, BL31, U-Boot, smc | pm51.c, bl31.c, smc.S |
| 23c0bcc0..23c0c444 | memcpy, memcmp, memset, caches | libc.c, cpu.c |

## DDR
The steps of infinity7.md with one channel, no PLL check, and the DLL sequence with PHY .E0 = C1 C3 C1 C3 C0 added.
No software training. MR0 0B50 with DLL reset and 0A50 at 2666; 1D04, 1C04 at 3200.
- 1610.3E: 71 low half alone, 73 high half alone, F1/F3 one half only, 31/33 unequal, 0 both equal. The Nanya 8 Gbit and Samsung
  builds also write 73 before the probe.
- Driver trims: fuses 1023.48, twice the step, 5-bit values saturating at 0 and 31.
- Resume (0034.41 == BABE): other values for the PHY PLL and part of the uMCTL2, RTC latched. The size probe and the BIST
  write DRAM on resume too, in the vendor's as in ours.
- The four builds differ in the tables only: timings, VREF, delays, ODT, address map.

## Checks (tools/profiles/pioneer5.py, tools/infinity7_board.py --soc pioneer5)
- tools/compare.py, 60 runs each, 73 registers randomised, halves, resume, RTC latency, oscillator count: 88796, 88916, 88976, 89156
  events, 0 mismatches but the USB trim below, which is checked to be the only one.
- Full chain with BL31=2 PM51=1 and the SDK's PM8051.bin, all four pairs, both U-Boot kinds: 484 to 490 registers, SMC,
  U-Boot, BL31 with its address, PM51: 0 differences.
- The 16 cases of infinity7.md, and 682 eFuse calls: equal but for 96 writes refused on purpose.
- The model found PM51 looked for at a rounded address in ours.

## Deliberate differences
- USB port 2's trim comes from its own word 0x51; the vendor uses port 0's field again.
- Waiting for the RTC ends after 20 rounds; the vendor's never does.
- 1122.00 and 1018.1F = 9D, which the IPL_CUST writes, are written by ours before U-Boot is loaded.
- Fused-off blocks halt only with DISABLED_HALT=1. eFuse writes as infinity7.

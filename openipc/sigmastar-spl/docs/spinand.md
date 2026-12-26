# SPI NAND boot device, all families

Nothing here was tested on silicon. bank.index = 0x1F000000 + bank*0x200 + index*4. Pages are 2 KiB, blocks 64 pages
unless said otherwise. Addresses are offsets into each image. Images: openipc/*.

Product files: src/store/{nand.h,spinand.c,nand_cis.c,parts_pni.c,nand_ecc.c,nand_write.c}, tools/nand_{model,image,check,
formats,writes}.py.

## Options (nand.h)
| option | default | what |
|---|---|---|
| NAND=1 in CONFIG | off | builds the store in (soc.mk of each family) |
| NAND_TABLE | 1 | clock, read command, QE, unlock, ECC meaning from the chip's record |
| NAND_CONTINUOUS | 0 | the vendor's multi-page reads (three kinds); a run that fails is read again page by page |
| NAND_BBT | 0, writes | bad block table "HTBB" in the odd blocks of CIS |
| NAND_SCRUB | 0, writes | rewrite a block that needed correction, through a spare block of BBM; needs BBT |
| NAND_TABLE_UPDATE | 0, writes | store the found record and the adjusted partition table |
The three writing ones are #error for families without SNI tables.

## infinity6c IPL (a0000000) and IPL_CUST (23400000), g29c2312
| IPL | CUST | what | ours |
|---|---|---|---|
| 0e94 | - | OTP 101f.3e: SoC ECC or the chip's | soc_nand_ecc (family) |
| 2e6c 2f02 | 11f8 1268 | status and ready wait | nand_wait |
| 2f4a | - | reset | nand_init |
| 2ab8 2a64 2ada 2b04 | 14c0 16cc | FSP transfers, write enable, die select | transfer, nand_die |
| 2b58 2d98 2e10 | 14e4 1448 | page open, cache read by BDMA or FSP | nand_page_open, nand_cache_read |
| 36f8 | 20b0 | page read, with FCIE decoding | nand_page_read, nand_ecc_read |
| 3bb4 3bf4 | 26d4 | block bad, first bad in a range | nand_block_bad, first_bad |
| 3c48 3acc 3d70 | 25ac | read over bad blocks, page loop, list | nand_read |
| 3b14 31a4 3178 | | continuous reads, kinds 1/3 and 2, busy poll | option NAND_CONTINUOUS |
| 3048 308c 332c | | feature change, on both dies, read mode | nand_feature_change, unlock, qspi_mode |
| 0d38 0d74 | 0dd8 | plane column, dummy and wire mode | nand_column, qspi_mode |
| 0eac 0ed0 0efc 2688 27a4 27f8 | 0e40 | FCIE addresses, wait, reset, setup | nand_ecc.c, families with SOC_NAND_FCIE |
| 2634 3684 28ec | | table check, geometry, use of a record | nand_cis.c, parts_pni.c |
| 5324 | | record search, list search, table search | nand_record_find, look_sni |
| 4a44 | | table over bad blocks: groups, stages | adjust_groups, adjust_stages |
| 4300 4354 4ccc | 1ccc 2ec4 | partition by copy or active, load with backup | parts_pni_find, load.c |
| 2f74 2fe8 | 1900 | erase | nand_erase, writing options |
| 33b4 2b9c 3dcc 40c8 4158 41ac | 2760 2aec 2d60 | program (BDMA, FSP, FCIE), block write, mark bad | nand_write.c; FSP only, no BDMA program |
| 41d4 | | rewrite a CIS block | nand_record_store, nand_table_store |
| 4920 4944 29b8 2728 2700 43a0 | 19d4 0da4 2b40 | bad block table | NAND_BBT |
| 4550 444c | 2ec4 2d88 | scrub, resume, make the backup active | NAND_SCRUB |

## Older families
| what | i2m IPL/CUST | i6 | i6b0 | i6e | m6 |
|---|---|---|---|---|---|
| BDMA page data | 0b40 / 0618 | 021c / 05dc | 0750 / 0a5c | 0d04 / 10cc | 29bc / 16f4 |
| FSP bytes, wait | 0c00-0cb0 / 06d0-0768 | 02b4-0304 / 0674-06c4 | 07f4-0834 / 0b00-0b40 | 0d90 0dac / 1158 1174 | 09a8-09e8 / 0a80-0ac0 |
| status, ID, reset, feature | 0cf8-0da8 110c-12b8 / 07d0 0818 0b5c-0c88 | 0340-05c8 / 0700-08ac 1544 | 087c-09cc 0fb0 / 0b88-0cd8 1348 | 0e4c 0e94 / 1214 125c | 0a24-0c14 23f4 / 0afc-0cb4 149c |
| find a partition | 0f9c / 09c8 | in 080c / 0970 | in 0b68 / in 0e60 | in 0fb8 / in 1380 | in 2d10 / in 1a48 |
| load over bad blocks, backup | 1468 / 0cf0 | 080c / 1b14 | 0b68 / 0e60 | 0fb8 / 1380 | 2d10 / 1a48 |
| page read or program FSP blocks | 12f4 139c | 0610 / 158c | 1004 / 139c | 12a8 | 243c / 14e4 |
| record and list search | in 1468 | in 0d34 | in 1230 | in main | 0d2c 30ac 316c 2ff4 / 0dcc 1d2c |
| clock by record | in main | none | in main | none | 264c 2738 |
All of them: spinand.c, nand_cis.c, parts_pni.c, soc_nand_setup and soc_nand_clock.
infinity2m-ssr621q-ipl.bin 175c: page read as infinity2m's.
Not ported: infinity6 IPL_CUST 176c erase, 1818 mark bad, 18b0 reprogram and "ChkHealthy" in 1dec. On every boot it reads
the IPL's own blocks and rewrites them, or marks them bad, by their ECC status. It rewrites the image that is running with no
CRC of it and no second copy first; power lost there leaves no IPL. No other family has it.
Not ported: empty stubs "Not implemented" of infinity2m (0ac4, 0ad4 in CUST).

## ifliegen, iford
| ifliegen IPL / CUST | iford IPL / CUST | what | ours |
|---|---|---|---|
| 1d94 1dbc / 2268 212c | 2434 / 0c1c | SNIF, partition table check | nand_cis.c, parts_pni.c |
| 5cec / 367c | 991c / 4b88 | record, list, table search | nand_record_find, look_snif |
| 5a48 | in 991c | "cis upd": writes the CIS | not ported: writing options are SNI only |
| 4a1c 4ab8 6068 | 3750 4140 / 2914 31ac | BDMA, FSP | spinand.c |
| 4d98 4e1c / 2e70 | 39e0 3a64 / 2ad4 2b58 | feature change, buffer mode | nand_feature_change |
| 53cc / 314c | 4a5c / 3ac8 | page read, ECC, streaming | nand_page_read, run_buf0 |
| 58fc 59c4 | 4638 3b5c / 36a4 2c50 | program, erase | not ported, as above |
| 2cb0 2d88 / 3074 | 4560 45cc / 35cc 3638 | partition by copy or active | parts_pni_find |
| 2e04 | 0a54 0b14 / 0890 0950 | clock; iford also tunes the read phase | soc_nand_clock (family), see hooks |
| - | - / 2814 2e28 | BDMA straight into the xz decoder | not ported: speed only |
| 3680 | | loads TF-A or OP-TEE first | the family's work: store_load of "TF_A", "OPTEE" |

## infinity3
IPL has no SPI NAND code by name but "[SNAND]", "[PNAND]", "spi2fcie", CUST "Default load block 16 (IPL_CUST)",
"22 (UBOOT)". Its SPI NAND goes through the FCIE ("SPI2FCIE"), not through FSP and BDMA. This store does not cover it, and
we have no infinity3 NAND image or dump. Not started.

## Formats
- Record "SNI", 0x200: "MSTARSEMIUSFDCIS", at 0x10 id length and id, geometry from 0x20 (spare, page, pages, blocks, sector,
  planes, wires, no DMA, MHz), 0x2E.. U-Boot's block and the IPL's. Longer one: "SSTARSEMISNIV000" at 0x50, profile at 0x64,
  CRC32 of 0x1DC bytes at 0x1DC.
- Record "SNIF", 0x400: SNIB in front, at 0x100 "SNIF", CRC32 of 0x2F8 bytes from 0x108, id at 0x108, profile at 0x148.
- Table, old: sum, geometry, count, then block, blocks, type, spares. 1 IPL_CUST, 3 IPL, 6 UBOOT, 13 ENV. First of a type is
  the main copy, the next the backup. Page 1 of blocks 0..8, even ones.
- Table, new: "SSTARSEMICIS0001", sum, length, 32-byte parts: name, copy, backup, active, group, offset, size, device. The
  device has to be 0 on ifliegen and iford; infinity6c does not look.
- infinity2m, infinity6: a record whose byte 0x30 is not 0 beats the
  table: U-Boot at the block in byte 0x2E, backup 6 (infinity2m) or 3 (infinity6) blocks on. infinity6 then hunts for the
  uImage header in ten blocks. SOC_NAND_HINT.
- Without a table: SOC_NAND_UBOOT/UBOOT2.

## Hooks: what each family has to write
| family | FSP/QSPI | soc_nand_setup | soc_nand_clock |
|---|---|---|---|
| infinity2m | 16/17 | 1004.02=20 101e.50=0 0017.7a=0 000e.35=8 | connected, clock by board line |
| infinity6, 6b0 | 16/17 | the same | connected; infinity6 fixed 54 MHz, 6b0 by record |
| infinity6e | 100d/100e | 1004.02=20 101e.50=0 100e.7a=0 000e.35=8 | connected; the vendor writes none |
| mercury6 | 16/17 | 101e.50=0 0017.7a=0 000e.35=8 | connected, 54/86/104/108 |
| infinity6c | 16/17 | as NOR, + 0017.67=4000 | as NOR |
| ifliegen (port connects the store) | 100d/100e | 100e.47 bit0=0, 100d.03 bit0=0, 1007.1a=1 1007.34=1 1015.2c=and FEEE or 0101, 100c.48 bit0=0, 100e.0a bit0=0, 100e.66=30 100e.67=8000 | 1038.32 field C00, 1016.2a=0 (54) or 4, then bit 4 |
| ifado (no vendor loader; from the vendor's U-Boot) | 16/17 | none: soc_flash_clocks writes 0017.40 bit4=0 1007.1a=1 1007.34=1 0017.67=4000 | as NOR |
| iford | 100d/100e | 1007.1a=1 1007.34=1 1015.2c=0 100c.48=0 100e.0a bit0=0 100e.66=18 100e.67=8000 | 1039.00=9999 .01=15 .36=0 .32=1 .33=0 .34=0 .35=2 .37=0; 1038.32=c, 1015.2a=4 then bit 4 |
iford then tries read phases 1039.31=0,1,.. (1039.39=0, clock 1015.2a to 0|10 and back to 4|10 around each) and reads 64
bytes of its SNIF at each. Its soc_nand_clock can do that with nand_page_read(); the store needs nothing more.
ifliegen, iford and ifado need SOC_NAND_PARTS NAND_PARTS_SNIF. The vendor's record is not in IMI there but passed on by "SHMEM".
100e.67: bit 15 lets the controller end a chip select by time, 0x4000 is off. Written by infinity6c (4000), iford (8000) and
ifliegen (8000, 4000 around a DMA); never by infinity2m, 6, 6b0, 6e, mercury6. 1002.1a/1b likewise: SOC_NAND_LONG_DMA.
0017.7d: 0800 two-byte address, 1000 dummy. The SDK's infinity2m, infinity6 and at places 6b0 use 3800 but 1800 for pages
of the second plane; XM's infinity2m, 6e, 6c, m6 1800 always. Ours 1800 always: right for both planes, and U-Boot's driver
writes the register before each read.

## The vendor's behaviour worth knowing
- infinity6c IPL, stock layout: its first boot erases and rewrites the even CIS blocks, then block 1. Power lost after one of
  the erases, and the next boot reads the blank page 0 of the block into the buffer that holds the geometry: 0xFFFF pages a
  block, and the erase loop goes through the whole chip. Seen for 13 of 28 cut points. OpenIPC's layout is not
  affected (cut at each of its 4 writes and later: boots), since only block 0 is rewritten and block 1 has the copy.
- infinity6c IPL_CUST loops for ever with a BBM partition in the table: the block size its bad block table loop steps by is
  never set in this build. Scrubbing can't have run on a camera with this pair.
- infinity6 IPL_CUST looks for a bad mark only at an image's first page: a bad second block breaks the boot. infinity6b0
  the same, and it does not go to the backup when a page has lost data. infinity6e ignores ECC errors.
- infinity2m does not wait after 31h on GD5F1GQ4UEYIH.
- ifliegen takes timeouts from the record on page 0; with the SDK's generic one its own boot stops at TF-A.
- infinity6b0 g05c44be writes the flash clock to 000e.00 by mistake (0x10, 0x50), CUST to 000e.20.
- Table without groups, U-Boot's first block bad: the vendor keeps the size, into the next partition.

## Ours differs on purpose
- Nothing writes the NAND unless a writing option is on.
- A dead main copy goes to the backup in every family; without one it halts. The vendor loops, halts or runs garbage.
- Every block is checked for its bad mark, not only an image's first.
- A backup is a partition of the same type or name only.
- U-Boot without a group that starts late ends where the table says, not one block later.
- ECC status 0x30 is "corrected" with any record but those that say otherwise; the ifliegen and iford IPL call it lost with
  flag 08, which is wrong for Micron and Toshiba. All images have a CRC, so nothing wrong runs.
- Ready is waited for after 31h and 3Fh, ECC is looked at after the last page too.
- A CIS with only block 0 programmed is enough.
- 0017.7d is 1800 at all times (above).
- Record and table are stored in even blocks below the one they were found in (the vendor's rule), the bad block table only
  when the record and table are there already.
- Program loads go through the FSP, 7 bytes at a time, not by BDMA: slow, and only for the writing options.

## State at U-Boot's first instruction, infinity2m
0016.60-62 6a 6b: last FSP command and its sizes. 1002.01 03 04 06 07 08: last DMA. 1004.02: same value 0x20, one is written as 16 bits. All leftovers; U-Boot's driver sets each before use.
0017.7d: real setup, 3800 against 1800, harmless as said above. 0017.67 and 1002.1a/1b were ours only and are gone.

## Checks
- tools/nand_check.py, Unicorn, vendor IPL + IPL_CUST against ours: table in SRAM, U-Boot's pages in order, chip features,
  SPI clock, result, second boot on what the vendor left. 60 records, own and from the list; each block 0..37 bad, pairs;
  page faults; SoC ECC; 40 random. Three builds, 566 each, 0 failed.
- tools/nand_formats.py: IPL_CUST of infinity2m, 6, 6b0, 6e, mercury6 alone, record and table put in SRAM: 360, 0 failed.
  In 19 of them the vendor halts and ours boots; listed by the tool. In all of them ours is also held against the layout
  itself: the first whole copy, exactly its pages, no data read from a marked block. Without that a build that ignored
  bad marks passed on infinity6: its search for the uImage header finds the next block, and where that does not help
  the vendor halts.
- tools/nand_writes.py: 78 cases of scrubbing, power cuts, worn blocks, on ours.
- ifliegen and iford chains in QEMU against ours in Unicorn on one raw image, 13 cases each: same
  pages. Only with the chip's own record on page 0. The list search for them is ours alone.
- QEMU to the prompt: ssc377 (4 builds), ssc335, ssc325 (also with bad blocks), ssc338q, ssd202d.
- Unicorn leaves the IT state behind when an IT block ends in a store and memory writes are hooked: the next block's first
  instruction is skipped without a word. mercury6's IPL_CUST crashed by it. nand_model.py works around it; emu.py does not.
- Mutations, clean run in private copies (132 infinity6c checks, 30 of the old families; plane: 180 and 115):
  none 0/0 failed; one block too many skipped 2/8; bad mark read at the wrong column 34/14; bad marks ignored 34/14;
  offsets not moved right 56/0 (that code is for the named table only); no plane column 12/20; ECC result ignored 6 of 236 / 15
  of 30. The last was 0 for the old families at first: a lost page's data was spoilt too and the image CRC gave the same
  result, hence the fault "reported lost" (status bad, data whole). An earlier run had two copies of the script in the same directories and was thrown away.
- ssc034a with the ifliegen port (NAND=1, 21936 bytes): prompt in QEMU. That port sets SOC_NAND_SOFT_CS 1; the vendor only
  clears 100e.0a and never drives CS by software. It has no soc_nand_setup, so none of the pads and 100e.66/67 above.

# openipl

An open first-stage loader for MStar and SigmaStar camera SoCs, in C. It takes the place of
the vendor's `IPL` and `IPL_CUST`: clocks, DRAM set-up and training, then U-Boot from flash.

**On silicon three boards have run it**: an SSC335DE, started from an SD card, DDR3 at 1866, up
to U-Boot's prompt; a camera with an SSC375A (ifado, package strap 18), 64 MiB DDR2 at 1333,
started from SPI NOR at power-on and after a reboot from Linux, up to Linux; and a camera with an
SSC385, DDR2 at 1333, from SPI NOR up to Linux on both cores. Every other part is
compared with the vendor's loaders in emulation only.

## Build

    make SOC=ssc338q                            # build/ssc338q/ipl.bin
    make SOC=infinity6c CONFIG="SD=1 AUTH=1"    # options, see below
    make all                                    # every part
    make image SOC=ssc338q UBOOT_DIR=../..      # the loader and U-Boot, both from source

`SOC` is a part or a family. The compiler is `arm-linux-gnueabihf-gcc`, or `CROSS_COMPILE`.

| Family | Parts | DRAM | Boots from | Loader / room, bytes |
|---|---|---|---|---|
| infinity3 | MSC313E, MSC316DC, MSC316DM, MSC316DE, MSC316QE, MSC318 | DDR2, DDR3 | NOR, SD | 14320 / 45056 |
| infinity2m | SSD201, SSD202D, SSR621Q | DDR2, DDR3 | NOR, SPI NAND, SD | 15120 / 36864 |
| infinity6 | SSC323, SSC325, SSC325DE, SSC327DE | DDR2, DDR3 | NOR, SPI NAND, SD | 13744 / 36864 |
| infinity6b0 | SSC333, SSC335, SSC335DE, SSC337, SSC337DE | DDR2, DDR3 | NOR, SPI NAND, SD | 14096 / 36864 |
| infinity6e | SSC30KD, SSC30KQ, SSC338Q, SSC339G | DDR2, DDR3 | NOR, SPI NAND, SD, eMMC | 15232 / 40960 |
| infinity6c | SSC377, SSC377D, SSC377DE, SSC377QE, SSC378DE, SSC378QE | DDR2, DDR3 | NOR, SPI NAND, SD, eMMC, USB | 18400 / 36864 |
| mercury6 | SSC359G, SSM613D, SSM613Q, SSM616D, SSM616Q, SSM633Q, SSM650G, mercury6-ddr1866 | DDR3 | NOR, SPI NAND, SD, eMMC | 16912 / 32768 |
| ifado | SSC373, SSC375, SSC375D | DDR2, DDR3 | NOR, SPI NAND, SD | 16592 / 32768 |
| iford | SSC029A, SSC029B, SSC029C, iford-lpddr4x | DDR3, DDR4, LPDDR4X | NOR, SPI NAND, SD, eMMC, USB | 19472 / 57344 |
| ifliegen | SSC034A, SSC034B | DDR2, DDR3 | NOR, SPI NAND, SD, eMMC, USB | 17808 / 49152 |
| infinity7 | infinity7-lpddr4 | DDR4, LPDDR4 | eMMC | 17744 / - |
| pioneer5 | pioneer5-nanya-8g, pioneer5-nanya-16g, pioneer5-samsung-16g | DDR4 | eMMC | 16800 / - |

Sizes are of the default build. Everything but NOR is an option: `NAND=1`, `SD=1`, `EMMC=1`,
`USB=1`; the make fails where a family has no such thing. infinity7 and pioneer5 start U-Boot
through TF-A's BL31 off an eMMC boot partition; which parts they are is not known here.

One image serves all packages of a family, told apart by the straps, except where nothing on
the chip tells the DRAM:

- **ssc029a** (DDR4) and **iford-lpddr4x** have builds of their own.
- **msc313e** and **msc318** have a fixed DDR type.
- **infinity6**: `DDR_SET=0` is DDR3-1866 as in most vendor builds, `1` the values of g1cfaee6,
  `2` DDR3-2133. Take what the board's own loader has.
- **ssc339g** (infinity6e) has the DRAM values of a six-layer board, as its one known camera needs.
- **mercury6-ddr1866**, **infinity7-lpddr4** and the **pioneer5-...** names pick a DRAM too.

## Boot images

`SPL=open ./build.sh ssc338q` in U-Boot's top directory writes the usual image and, as
`output/u-boot-ssc338q-nor-openspl.bin`, the same one with openipl for the vendor's stages.
**ssc373, ssc375, ssc385, ssc385d and ssc387 have openipl only**: one image,
`output/u-boot-<soc>-<nor|nand>.bin`, and no `-openspl` file. For ssc373 and ssc375 there is no
vendor loader in the tree either.

`make image` leaves `build/<soc>/boot.bin` for NOR: openipl, and U-Boot as an xz uImage where
the family's layout has it. With `UBOOT_DIR` U-Boot is built out of tree from a clean tree that
`build.sh` has put the shared layer in;
with `UBOOT=u-boot.bin` a ready one is taken. There is nothing of the vendor's in the image.
On ifliegen Linux needs PSCI to start the second core: `src/soc/ifliegen/monitor.c`
answers it, with suspend and the fuse service (**it can burn fuses**). `CONFIG=TFA=1` takes the vendor's TF-A instead (`TFA=`, by default the one in `UBOOT_DIR`).

    python3 tools/mkboot.py --soc FAMILY --ipl ipl.bin --into stock.bin --out boot.bin

puts openipl in an image that already has the vendor's stages, on NOR or SPI NAND. NAND needs
this: the mask ROM reads the chip's record from the first pages, and those tables are kept.

## Booting from an SD card or USB

For a camera whose flash is empty, broken or removed. Tried on the SSC335DE; the other
infinity6b0 parts, SSC333, SSC335, SSC337 and SSC337DE, have the same loader.

1. Format an SD card as FAT32.
2. Copy `u-boot-<soc>-nor-openspl.bin` to its root directory and **rename it to `IPL`**: capital
   letters, no extension. Windows hides extensions, so turn them on and check that the name is
   not `IPL.bin`.
3. Put the card in and power the camera on. The mask ROM is known to take the card when it cannot
   read the flash: with the chip removed, or with pin 6 (clock) of a SOIC-8 SPI NOR shorted to
   ground at power-on. Remove the short once text appears.

The serial console, 115200 8N1, then shows

    OpenIPC SPL g0123456789a (Dec 25 2026 - 12:00:00 +0000)
    SoC:   infinity6b0, package 0a
    Reset: power-on
    DRAM:  128 MiB DDR3-1866, test OK
    Booting from MMC
    Found IPL, 232188 bytes
    Jumping to U-Boot

and U-Boot. One file is enough: the ROM starts the loader at its beginning, which takes U-Boot
from the same file. To try another U-Boot, put its uImage next to it as `UBOOT`; that one goes
first. With a card in, these builds look there before the flash on every start.

**U-Boot saves its environment to the flash at `0x40000` when it finds none there.** Back up a
flash with the vendor's firmware before you start U-Boot with it connected.

The file has to be the `-nor-openspl` one: the ordinary images have the vendor's loader, which on
these parts cannot read a card, and in the NAND ones the loader is not at the beginning.

ssc373 and ssc375 images have `SD=1` too, but look at the flash first and take U-Boot from the card
only when the flash has none that is good: `UBOOT`, or `u-boot-<soc>-nor.bin` renamed to `IPL`.
With no card either they wait for it on the serial port. Their mask ROM
knows a card as a source (`docs/ifado.md`), nobody has tried it. On the
other families SD is an option, `SD=1`, that is off in the images, and nobody has tried
renaming the file there; on infinity3 it cannot work, as the image has the loader at `0x4000`.

**USB:** renaming a file does not help there, a USB stick is not known to start any of these
parts. Over USB the mask ROM is a device that waits for SigmaStar's tool on a PC; `USB=1` builds
of infinity6c, iford and ifliegen go on with that session. Once U-Boot runs, it can read a stick.

## Options

`make CONFIG="AUTH=1 INFLATE=1"`. Common ones, with their defaults in `src/include/config.h`:

| Option | Default | |
|---|---|---|
| `POST_CODES` | on | progress codes in `1004.00`-`02` |
| `BOOT_TIMES` | on | boot times for the SDK's U-Boot and kernel; off on infinity3 |
| `RESET_CAUSE` | on | print it |
| `FLASH_TABLE` | on | clock, read command, quad enable and unlock per NOR chip, from the table in flash |
| `PARTS` | on | partition table, with backup copies |
| `UART_LOAD` | on | take U-Boot from the serial port, see below; off on infinity3 |
| `FLASH_STATUS` | off | print the protection bits |
| `FLASH_TABLE_UPDATE` | off | **writes flash**: store the entry of a newly found chip |
| `AB_SLOTS` | off | **writes flash**: A/B copies by the environment; ifliegen, iford |
| `DISABLED_HALT` | off | halt on parts with fused-off blocks |
| `INFLATE` | off | uImage compression 9, raw deflate |
| `AUTH` | off | check signatures when the header or a fuse asks |
| `CHAIN_CUST` | off | run the vendor's `IPL_CUST` and not U-Boot |
| `EFUSE_SERVICE` | off | **can burn fuses**: the vendor's read and write routine |
| `MONITOR` | off | SMC, context and CNTVOFF helpers that nothing calls |

`NAND_BBT`, `NAND_SCRUB` and `NAND_TABLE_UPDATE` of infinity6c **erase and write flash** as the
vendor's NAND loader does. `SD=2` tries a card first on infinity6 and infinity6c, whatever the
straps say. A family's own options (DDR values, `RESUME`, `FAST_BOOT`, `OPTEE`, ...) are in
its `soc.h` and `soc_priv.h`.

A signed build ends in the key for the next stage: `make CONFIG=AUTH=1 KEY=modulus.bin`, or no
`KEY` for the one in the fuses. How the mask ROM checks the IPL itself is not known.

## Serial loading

When the boot source is the serial port, or tabs arrive in the first 100 ms where the family
looks for them, U-Boot's uImage is read from the console UART as raw bytes, 115200 8N1, with no
protocol. infinity3, infinity6b0 and ifado also wait for that when no U-Boot was found: send eight
tabs, wait for "Booting from serial", send the uImage. With `CHAIN_CUST` an `IPL_CUST` image is taken as well.

## Source

| Path | |
|---|---|
| `src/cpu` | reset code, caches, GIC, linker scripts |
| `src/common` | the way from flash to U-Boot: uImage, xz, deflate, LZ4, signatures, console |
| `src/store` | NOR, SPI NAND, SD, eMMC, USB, serial, partition tables |
| `src/soc/<family>` | clocks, trims, DDR and boot order; `parts.mk`, `soc.mk`, `soc.h` |
| `docs/<family>.md` | what is in the vendor's loaders, and what of it is where here |
| `tools` | image tools and checks |

A new family is a new directory in `src/soc`; the Makefile finds it. A file there is taken
before one of the same name in the shared directories. That is used for signatures on
infinity2m, infinity3 and infinity6b0, and for mercury6's GIC. infinity6 takes most of
infinity6b0's code.

Registers are bank.index as in the SDK: address = 0x1F000000 + bank * 0x200 + index * 4.

## Checks

    pip install unicorn
    python3 tools/check_all.py --uboot ../.. --qemu QEMU [--vendor VENDOR]

runs everything on fresh builds, or with `-k REGEX` a part of it:

- **builds**: every register write and delay, in order, against each vendor build, with random
  fuses, reset values, DRAM sizes and data eyes. Register reads are not compared.
- **headers**: `mkipl.py`'s table of forms against every vendor IPL, and our images.
- **boot, auth, slots, stores, systems**: from reset to the next stage in Unicorn or QEMU, with
  flash chips, signatures and broken images.
- **hand-off**: both chains stopped at U-Boot's first instruction in qemu-bench; CPU registers,
  the last value of each peripheral register and the unpacked U-Boot are compared.
- **NAND, SD, eMMC, USB, FAT**: the storage drivers against models, with faults.

`VENDOR` holds the vendor's binaries, one directory per family; they are not in this
repository. U-Boot's images are taken from its `output`. QEMU does not model the
DRAM's timing: the vendor's DDR4 training fails there as ours does.

## Where it differs from the vendor on purpose

- `IPL_CUST` is not used; U-Boot is loaded directly.
- An unknown package, no DRAM or a failed BIST halts; many vendor builds carry on.
- Training results that do not fit their register field are clamped and reported.
- Waits have limits.
- A NOR chip's status registers are written only when something changes.
- U-Boot is found without a partition table; a backup copy is tried after any failure.
- The uImage load addresses are checked against DRAM and our own buffers.
- With `AUTH` U-Boot does not start without a valid signature. The vendor's infinity2m and
  infinity3 loaders start encrypted images unsigned; `DECRYPT=1` does that too. Not signed, as
  the images have no signature for them: BL31 on infinity7 and pioneer5 (CRC only), and PM51
  (`PM51=1`, header only). `RESUME=1`, the default on ifliegen, goes back to what is
  in DRAM without a signature.

More, by family, in `docs`.

## Not covered

- infinity3: SPI NAND and parallel NAND. The formats are in `docs/infinity3.md`; there was no
  image to test with.
- ifado: eMMC and USB. No vendor loader for SPI NAND or SD was found either: those two follow the vendor's U-Boot
  drivers, and the SPI NAND layout is iford's.
- mercury6: an eMMC on the second controller.
- iford: the hypervisor, PM RTOS and TF-A variants.
- ibopper, ifackel, jaguar1, souffle, infinity6f, mercury6p: the SDKs name them, but hold no
  loader for them.

## Image header

`IPL_` at 4, size at 8, at 0x0C a checksum of the bytes from 0x10: the sum of the 32-bit words
on infinity3, 2m, 6, 6b0 and 6e, CRC-16/MODBUS and a version on the others. With version 4 bytes 0x10-0x1F
are free and the image ends in `_LPI`. `tools/mkipl.py` writes it and stops the build if the form is not
the one of the die's vendor IPLs: `docs/header.md`.

## Origin

`xz/` is xz-embedded (0BSD), as in OpenIPC's U-Boot. The NOR code follows OpenIPC U-Boot's
`ms_sflash.c` (GPL-2.0+) and the SDK's GPL `drvSPINOR.c` and `drvFSP_QSPI.c`.

The register values and the order come from disassembling the vendor binaries. The C is
written anew, but not by a separate clean-room team.

# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this branch is

OpenIPC's U-Boot for Rockchip's camera SoCs. The tree is **mainline U-Boot
v2022.10**, the same release as the other `openipc-*` branches, plus:

- the OpenIPC boot layer, which is not in this tree: `build.sh` lays
  `shared/` from the `openipc` branch over it before building
  (`common/openipc.c`, `include/openipc.h`, the default environment in
  `include/configs/openipc-common.h` and `openipc/common.config`;
  `OPENIPC_SHARED_REF` names another revision, `OPENIPC_SHARED` a local
  `shared/` to take instead). Edit it there, not here. The SoC headers
  `include/configs/<soc>.h` hold its parameters (`OPENIPC_VENDOR`,
  `OPENIPC_CONSOLE`, `OPENIPC_SFC`, the NAND layout);
- the SoC support under `arch/arm/mach-rockchip/<soc>/`,
  `board/rockchip/rv11xx/`, `arch/arm/dts/<soc>-openipc*.dts*`.

| SoC | Targets | Status |
| --- | --- | --- |
| RV1106 / RV1103 (Cortex-A7, 64-256 MiB in package) | `rv1106`, `rv1103` (NOR and NAND images) | qemu-bench `-M rv1106`: SPL, U-Boot, env across reset, Ethernet, SD, recovery; **no silicon** |
| RV1103B / RV1106B (Cortex-A7, 64 MiB in package, peripherals from 0x20000000) | `rv1103b` (NOR and NAND images) | qemu-bench `-M rv1103b`: the same checks; **no silicon** |
| RV1126 / RV1109 (4 / 2 Cortex-A7, DDR3 up to 2 GiB) | `rv1126`, `rv1109` (NOR and NAND images) | qemu-bench `-M rv1126`: SPL, U-Boot, env across reset, Ethernet, SD, recovery; **silicon**: the NAND image on an Ebaina EB-RV1126-BC-191 boots OpenIPC through OP-TEE (below) |

`git show origin/openipc:shared/README.md` covers the OpenIPC layer
(default environment, `common/openipc.c`, env compatibility, the NOR and
NAND layouts); it applies here unchanged.

## Flash clock, read width and write protection

The shared layer's `OPENIPC_FLASH_READ_HZ` (50 MHz), `OPENIPC_FLASH_WRITE_HZ`
(25 MHz) and `OPENIPC_FLASH_WIDTH` (1) cap what the device trees allow
(75 MHz, `spi-rx-bus-width = <4>`), which stay as the board's limits.
`spi-nor-core.c` reads with FAST READ (0x0B, plain READ capped at 33 MHz),
everything else at the write clock, never quad; `spi-nor-tiny.c` (SPL) reads
on one line at 33 MHz; `nand/spi/core.c` skips x2/x4 and dual-I/O variants.
At probe `spi_nor_openipc_unlock()` clears write protection for every maker
(SR1 SRP0/SEC/TB/BP, SR2 CMP/SRP1, SR3 WPS with 0x98, Macronix WPSEL,
SST), QE kept, and the `SF: Detected` line ends with the read width,
opcode and both clocks. qemu-bench's m25p80 gives GigaDevice fast reads no
dummy cycles, so a `gd25q*` flash-type does not boot there; real parts do.
## SPI NOR parts not in the table

`spi-nor-core.c` (`CONFIG_OPENIPC`): a JEDEC ID that `spi-nor-ids.c` (or its
vendor options) does not list gets a generic entry, `jedec-<id>`: SFDP sizes
it (`SPI_FLASH_SFDP_SUPPORT`), its density accepted when a power of two from
1 MiB to 256 MiB with a 4-64 KiB erase, else the ID's capacity byte (0x14-0x1c: 2^n, 0x20-0x22:
64-256 MiB) with 64 KiB sectors and 4 KiB erase; neither, and the probe fails.
Its read width is OPENIPC_FLASH_WIDTH's, as for any other part. `spi-nor-tiny.c`
(SPL) takes any ID, sized by the capacity byte up to 16 MiB (else 16 MiB),
plain READ: it only reads u-boot.itb near the start. qemu-bench: zb25vq64,
p25q64h (capacity byte), is25wp256, w25q512jv (SFDP; its m25p80 gives RDSFDP
one dummy byte where the SFC model sends eight, so SFDP only parses with
that fixed), sst25vf016b (refused).

## SPI NAND parts not in the table

`drivers/mtd/nand/spi/core.c` (`CONFIG_OPENIPC`, `OPENIPC_FLASH`): an ID
that none of the `drivers/mtd/nand/spi/<maker>.c` tables lists is looked up
in the shared layer's `include/openipc-spinand.h`, in the four bytes
mainline reads (after the dummy byte, else from the first byte for the parts
that answer without one); failing that, its ONFI parameter page (OTP page 1,
read with 0x03 with the chip's ECC off, 0xB0 restored); else "unknown raw
ID" as before. The geometry must be 2 or 4 KiB pages, a 128 or 256 KiB
block, a spare area of at least 1/32 of the page and a power-of-two block
count. Two-plane parts are taken: the core selects the plane by the column
bit above the page. Such a part reads with 0x0B/0x03 on one line (3-byte
address for the parts whose table entry says so) and writes with 0x02/0x84,
its on-die ECC on, the spare area as mainline's no-ECC layout (bytes 2-63
free). ECC status comes from the entry's own field
(`openipc_spinand_uncorrectable()`); an ONFI part gets the parser's generic
2-bit field (10b uncorrectable); a corrected page reports the 4-bit
requirement as its bitflips, as mainline does when it cannot count them.
qemu-bench (`ingenic-spinand` with an ID override and an ONFI page, a local
patch to the model, not in qemu-bench): W25N01GV and MX35LF2GE4AB as before;
XT26G01A (0b e1) and the two-plane MX35LF2G14AC (c2 20) from the shared
table, an ONFI-only ID from its page, each erased, written, read back and
the environment saved; an uncorrectable page fails with -74; an ID in
neither is refused. The same change is on openipc-axera.

## Boot counter and ramoops

`board/rockchip/rv11xx/keep.c`. The counter is the last page of Linux's
memory (`osmem`, `mem=`), all of the DRAM by default (`rv11xx_osmem()`);
`board_get_usable_ram_top()` keeps U-Boot 36 KiB below the top
(`keep.h`), so it never relocates over it. Every kernel takes its device
tree from U-Boot (a multi-file uImage on NOR, a FIT on NAND), and
`ft_board_setup()` reserves the page there as `bootcount@<addr>`, which
OpenIPC's `bootcount-clear` finds. Below it, where the kernel's tree has
no ramoops node (RV1106/RV1103/RV1103B), 32 KiB for ramoops
(`ramoops@<addr>`); the RV1126's tree has `ramoops@8000000` (1 MiB). Either
way U-Boot sets record, console and pmsg to 4 KiB, as on the other
families. Both regions are mapped, not `no-map`: a `no-map` region at the
end of lowmem makes ARM end lowmem 2 MiB short. On the RV1126,
`ft_board_setup()` also reserves OP-TEE's memory (NAND, no-map).

## Relationship to mainline

```sh
git diff --stat v2022.10 HEAD
git diff --diff-filter=M v2022.10 HEAD      # the mainline files patched
```

Mainline v2022.10 has no RV1106. Its SoC code is ported from Rockchip's
vendor U-Boot (rockchip-linux/u-boot `next-dev`) to the v2022.10 driver
model (`priv_auto`, `of_to_plat`, `DM_DRIVER_GET`, `dev_set_priv`):
`arch/arm/mach-rockchip/rv1106/` (the SPL's `arch_cpu_init`: firewall,
watchdog, reset and PVTPLL setup; the debug UART's pins),
`drivers/clk/rockchip/clk_rv1106.c`, `drivers/pinctrl/rockchip/pinctrl-rv1106.c`,
`arch/arm/include/asm/arch-rockchip/{cru,grf,ioc}_rv1106.h`,
`include/dt-bindings/clock/rv1106-cru.h`, and the same set for the RV1103B
(`rv1103b/`, `clk_rv1103b.c`, `pinctrl-rv1103b.c`,
`rockchip,rv1103b-cru.h`).

Patched mainline files:

- `arch/arm/mach-rockchip/{Kconfig,Makefile}` (`ROCKCHIP_RV1106`),
  `drivers/{clk,pinctrl}/rockchip/Makefile`, `arch/arm/dts/Makefile`;
- `arch/arm/mach-rockchip/spl-boot-order.c`: a flash on a SPI bus that no
  SPL SPI-flash driver takes (SPI NAND) is `BOOT_DEVICE_SPI`;
- `common/spl/spl_fit.c`, `lib/lzma/LzmaTools.c`: LZMA images in the SPL's
  FIT (backport; U-Boot and its device tree are LZMA in `u-boot.itb`);
- `drivers/pinctrl/rockchip/pinctrl-rockchip.h`: `PIN_BANK_IOMUX_FLAGS_OFFSET`
  (backport);
- `drivers/net/{Kconfig,Makefile}`, `drivers/net/dwc_eth_qos.{c,h}`: the
  `rockchip,rv1106-gmac`, `rv1103b-gmac` and `rv1126-gmac` entries,
  `DWC_ETH_QOS_ROCKCHIP` and its glue `drivers/net/dwc_eth_qos_rockchip.c`
  (a table per SoC: the GRF's RMII bits and the SoC's own 10/100 PHY, or
  the GRF interface select and the CRU speed clock for an external PHY;
  Linux's `snps,reset-gpio`), the way `openipc-axera` has
  `dwc_eth_qos_axera.c`;
- `common/{Kconfig,Makefile}` (`OPENIPC`, `PRODUCT_SOC`, `PRODUCT_SOCMODEL`), `.gitignore` (`/output/`);
- `scripts/dtc/pylibfdt/Makefile`: the version without the `u-boot-`
  prefix, which current setuptools rejects.
- `drivers/pinctrl/rockchip/`: mainline's v2022.10..v2023.04 change to the
  core (mux routes moved into it, `IOMUX_L_SOURCE_PMU`,
  `PIN_BANK_IOMUX_FLAGS_OFFSET`) and to the drivers it touched, for the
  RV1126's;
- `tools/rkcommon.c`: mkimage's `rv1126` entry (`110B`, header v1), from
  v2023.04;
- `drivers/mtd/nand/spi/xtx.c`: XTX's XT26G02C (0b 12), the
  EB-RV1126-BC-191's SPI NAND, written from its datasheet (Rev 1.8):
  mainline's `xtx.c` has the A and D series only, whose ECC fields differ.
  The C series counts corrected bits in status bits 7:4 (1111b
  uncorrectable); the spare is 128 bytes, 0x40-0x73 the parity (the vendor
  U-Boot and kernel say 64). The SPL's loader reads the ID to decode that
  field (`board/rockchip/rv11xx/spl_spi_nand.c`);
- `drivers/mtd/nand/spi/gigadevice.c`: the GD5F2GQ4UExxG (0xd2), from later
  mainline (the RV1109 camera's SPI NAND);
- `drivers/gpio/rk_gpio.c`: v2024.01's, which drives the v2 GPIO banks
  (hiword-masked, low and high halves) these SoCs have; v2022.10's writes
  the v1 layout. The RV1126's PHY reset is the first user.

The RV1126 comes from mainline v2023.04 (`arch/arm/mach-rockchip/rv1126/`,
`clk_rv1126.c`, `pinctrl-rv1126.c`, `cru_rv1126.h`, `grf_rv1126.h`, the
bindings) without its TPL: rkbin's DDR blob initialises the DRAM, as on
the other two.

Vendor driver changes worth knowing:

- `clk_rv1106.c` takes `ARMCLK` as the APLL. Mainline probes the reset and
  sysreset devices, which share the CRU's node, with the CRU's
  `assigned-clocks`; the vendor driver had no `ARMCLK` and failed them.
- Its reset device is bound at `PMUSOFTRST_CON00` (0xa00) with banks to the
  CRU's end: the binding's IDs are `(offset - 0xa00) / 4 * 16 + bit` over
  every CRU block (`SRST_A_MAC` is VO 0x1ca04 bit 8). The RV1103B's count
  the same way from PERICRU's 0xa00 to PMU1CRU at 0x80000.
- `clk_rv1103b.c` has no `CLK_GPLL_DIV12`, which the vendor tree assigns
  100 MHz: `rv1103b-openipc.dtsi` leaves it out (the kernel sets it).

## Build

```sh
./build.sh            # every SoC
./build.sh rv1106     # -> output/u-boot-rv1106-{nor,nand}.bin
./build.sh rv1103b    # -> output/u-boot-rv1103b-{nor,nand}.bin
./build.sh rv1126     # -> output/u-boot-rv1126-{nor,nand}.bin

Every SoC name gets its own NOR and NAND images: OpenIPC's ubwrite
fetches u-boot-${soc}-<flash>.bin by CONFIG_PRODUCT_SOC. The RV1103 and
RV1109 use their die's config fragment and device trees (build.sh's
dt_soc); only CONFIG_PRODUCT_SOC differs.
```

As on `openipc-hisilicon`, `build.sh` assembles `.config` from
`openipc/openipc_config`, `openipc/<soc>_config`, `openipc/nand_config`
(NAND only), the device tree and `CONFIG_PRODUCT_SOC`, then runs
`olddefconfig` and `make`. The shared `openipc/common.config` goes last. Binman needs swig, python3-dev, pyelftools and
`lzma_alone` (`lzma-alone` on Debian). The toolchain is
`arm-linux-gnueabi-` (`CROSS_COMPILE`).

The image, written at flash 0, is the boot partition:

- **ID block**: `openipc/rockchip-idb.py` packs it in the current format
  (`RKNS`, header v2: SHA-256 per image, the header's hash at 0x600) from
  the DDR-init blob, `openipc/rv1106_ddr_924MHz_v1.16.bin` (rkbin; its
  licence `openipc/rkbin-LICENSE` allows redistribution), and the SPL. The
  mask ROM runs the blob from SRAM, then loads the SPL at DRAM 0.
- **`u-boot.itb`**: the FIT (binman, `rv1106-u-boot.dtsi`) the SPL loads:
  U-Boot and its device tree, both LZMA.
- **NOR**: the ID block at 0x8000, `u-boot.itb` at
  `CONFIG_SYS_SPI_U_BOOT_OFFS` (0x1a000), all before the environment at
  0x40000. **Unverified on silicon**: the ROM is only known to take an ID
  block at 0x10000 (both XM camera dumps); 0x8000 is Rockchip's NOR layout.
- **NAND**: the ID block in block 0 and again in block 1, `u-boot.itb`
  from block 2 (0x40000), in the 768 KiB boot partition. The SPL reads it
  with `board/rockchip/rv11xx/spl_spi_nand.c` (v2022.10 has no SPI-NAND
  loader for the SPL), skipping bad blocks.

`build.sh` refuses an image whose ID block overruns `u-boot.itb` or whose
`u-boot.itb` overruns the boot partition. The NOR images are tight (4 KiB
to spare on the RV1126/RV1109, 8 to 9 KiB on the others). U-Boot has no gzip (`openipc/openipc_config`): OpenIPC's
Rockchip kernels are self-decompressing zImages, held uncompressed in a
FIT or uImage, so a gzip-compressed kernel image will not boot. The NAND
build keeps zlib for UBIFS. Also the device tree is `rv1106-openipc.dtsi`, the SoC as U-Boot sees
it, not the vendor's whole `rv1106.dtsi` (37 KiB), and the commands no
OpenIPC script uses are off (`openipc/openipc_config`). LTO saved only
4 KiB, and grew the SPL.

## RV1106 / RV1103

### Boot

- The SPL runs at DRAM 0. After init its stack is at 9 MiB with a 1 MiB
  simple heap below it (the FIT and LZMA buffers), clear of the ATAGs at
  0x1fe000 and U-Boot at 2 MiB.
- It boots from the flash the ROM came from (`u-boot,spl-boot-order =
  "same-as-spl"`): the boot source at SRAM 0xff6c0010 maps through
  `boot_devices[]` (`rv1106.c`) to the SFC's flash.
- U-Boot takes the DRAM size from the DDR blob's `ATAG_DDR_MEM` at
  0x1fe000 (`board/rockchip/rv11xx/rv11xx.c`).

### Layout and environment

- **NOR**: OpenIPC's (env at 0x40000, the kernel at 0x50000).
- **NAND**: `768k(boot),256k(env),-(ubi)`. The mainline spi-nand device is
  registered as `nand0` in `board_nand_init()`, as on `openipc-axera`.
- **`osmem`**: when unset, the board sets it to all of the DRAM. The
  Rockchip kernel reserves media memory itself (CMA from its device tree)
  rather than behind `mem=`.
- **Console**: `ttyFIQ0,115200`, the vendor kernel's FIQ debugger on UART2.
- **Reset**: the CRU's `GLB_SRST_FST` (0xff3b0c08 = 0xfdb9, mainline's
  `rockchip_sysreset`).

### Hardware

- **UART2**: 0xff4c0000, 24 MHz.
- **SFC**: 0xffac0000, NOR (`jedec,spi-nor`) or NAND (`spi-nand`), 75 MHz.
- **GMAC**: DWC QoS 4.20a, 0xffa80000. It runs RMII to the SoC's own
  10/100 PHY at MDIO address 2, enabled through the VO GRF `MACPHY_CON0`.
  The bandgap trim is left at 0; the kernel trims it from the OTP.
- **SD**: DW MMC, 0xffaa0000, pins on GPIO3_A1-A7 (pinctrl).

### Verification (qemu-bench `-M rv1106`)

```sh
# NOR: 16 MiB, the image at 0
qemu-system-arm -M rv1106,flash-file=nor.bin -nographic \
    -nic user,tftp=<dir> -drive if=sd,index=0,file=sd.img,format=raw
# NAND: 128 MiB W25N01GV
qemu-system-arm -M rv1106,flash-file=nand.bin,flash-type=w25n01gv ...
```

Checked on both images:

- two boots: the first saves the default env, the second loads it (`OK`)
  and keeps a variable set before `reset`;
- `dhcp` and TFTP (CRC32 checked);
- `fatload` from the card (CRC32 checked);
- `script.txt` from the card run by the recovery on a firmware-less boot.

## RV1103B / RV1106B

The RV1106's boot chain and OpenIPC layout on a die with its peripherals
from 0x20000000; the RV1106's sections above apply, with these values.

- **ID block**: `openipc/rv1103b_ddr_924MHz_v1.07.bin` (rkbin, the
  `RV1103BMINIALL.ini` blob) and the SPL. Boot source at IRAM 0x210f6010.
- **SPL** (`arch/arm/mach-rockchip/rv1103b/rv1103b.c`): the secure timer
  at 0x20500000 (its control at +0x4, not mainline's +0x10), the firewall,
  watchdog and global-reset setup, and the HPMCU, which the mask ROM
  leaves running, put back in reset before U-Boot
  (`spl_board_prepare_for_boot`).
- **Console**: UART0 at 0x20540000; the kernel's is `ttyFIQ0,115200`.
- **Reset**: TOPCRU `GLB_SRST_FST`, 0x20060c08.
- **Flash**: the FSPI at 0x20d40000, mainline's `rockchip,sfc` driver.
- **GMAC**: 0x20800000. The GRF registers are in SYS GRF (0x20150000:
  `GMAC_CLK_CON` +0xa4, `MACPHY_CON0/1` +0xb0/+0xb4), and RMII mode is
  bit 2. The glue picks them by compatible.
- **SD**: 0x20d20000, pins on GPIO1_A6-B4.

Checked on qemu-bench `-M rv1103b` (64 MiB): both images, two boots with
the env kept, `osmem=64M`, DHCP/TFTP and SD (CRC32), and `script.txt`
recovery.

## RV1126 / RV1109

The same boot chain and OpenIPC layout, with these differences.

- **ID block**: the older format (header v1: an RC4-scrambled header,
  `110B`), which `build.sh` makes with mainline's
  `mkimage -n rv1126 -T rksd -d ddr:spl`, the way mainline documents it for
  the RK3399 with rkbin's blob. The blob is
  `openipc/rv1126_ddr_924MHz_v1.16.bin` (rkbin `RV1126MINIALL.ini`; it
  starts with `110B`). Boot source at IRAM 0xff700010.
- **NOR**: the 36 KiB DDR blob leaves little room, so the SPL drops the
  clock framework and its reset driver. The DDR blob has set the PLLs,
  the SFC and UART run on the rates it left, and `reset_cpu()` is
  `rv1126.c`'s. The SPL goes from 47 to 36 KiB, and `u-boot.itb` follows
  the ID block at 0x1a800 (`openipc/rv1126_config`). The image ends at
  0x3e749, 6.2 KiB before the environment.
- **U-Boot at 0x600000**, as mainline and the vendor have it. The SPL runs
  at 0, and its stack, BSS and heap are as on the RV1106.
- **Console**: UART2 M1 at 0xff570000, whose pins mainline's
  `board_debug_uart_init` sets, at 1500000 like the vendor's DDR blob,
  SPL, U-Boot and kernel (`openipc/rv1126_config`), so one terminal
  setting covers the whole boot. The kernel's console is
  `ttyFIQ0,1500000`.
- **Clocks**: the CRU takes the GPLL from the PMU CRU, so both CRUs and
  both GRFs are pre-relocation devices.
- **Reset**: `GLB_SRST_FST`, CRU 0xff490408.
- **SFC**: 0xffc90000 (the node is the vendor's; mainline has none).
- **SD**: 0xffc60000.
- **Ethernet**: an external PHY, configured in `rv1126-openipc-nand.dts`
  as the RV1109 SPI NAND camera's kernel device tree has it. That is RMII
  to the PHY at MDIO address 0, with the SoC driving the 50 MHz reference
  (`CLK_GMAC_SRC` from M0, `CLK_GMAC_TX_RX` in RMII mode). The pins are
  `rmiim0` plus the M0 clock-out on GPIO3 (function 2). The PHY reset is
  GPIO3_C5, active low, with 50 ms each side. The vendor U-Boot's own
  default, RGMII on M1, is its EVB's, not the camera's. The GPIO bank
  node is `gpio3@...` with `gpio-ranges`, from which `rk_gpio` takes the
  bank.

Checked on qemu-bench `-M rv1126` (1 GiB, the 256 MiB GD5F2GQ4UB model):
two boots with the env kept, `osmem=1024M`, DHCP/TFTP and `fatload` from
the card (CRC32), `script.txt` recovery, and the PHY reset released
(GPIO3 C5 an output, high).

On silicon, an Ebaina EB-RV1126-BC-191 (RV1126, 1 GiB DDR3, XTX XT26G02C
256 MiB SPI NAND, RMII PHY at 0; its vendor DT is Rockchip's
`rv1109-38-v10-spi-nand`). The NAND image from cold power-on and from
`reset`:

- the DDR blob trains the DDR3 (BW=32 Col=10 Bk=8 Row=15, 924 MHz);
- the SPL loads `u-boot.itb` from SPI NAND;
- U-Boot sees 1 GiB, from the blob's ATAGs;
- the environment is kept across reset;
- ping and TFTP work over the RMII PHY.

The vendor's ID block is the same format (`0ff0aa55`, RC4 off, init at
sector 4, `110B`), but the vendor keeps it at blocks 1, 3 and 5, with its
GPT in block 0. Reads through `xtx.c` matched the vendor U-Boot's
byte for byte (CRC32 over the first 3 MiB). Both see the same factory
bad blocks.

**OP-TEE and the supplies (NAND image).** Two things the vendor chain
does are needed before Rockchip's 4.19 kernel runs, and the NAND image
does both.

- **OP-TEE.** The kernel's PSCI (secondary CPUs, reset, cpuidle) is
  Rockchip's OP-TEE. Without it the kernel dies on its first SMC
  ("Bad mode in prefetch abort handler"). `u-boot.itb` carries rkbin's
  `rv1126_tee_ta_v2.16.bin` (`openipc/`, `RKTRUST/RV1126TOS.ini`, LZMA,
  about 208 KiB) as its `firmware` (`rv1126-openipc-nand-u-boot.dtsi`). The
  SPL loads it at 0x08400000 and enters it with U-Boot's entry in lr
  (`SPL_OPTEE_IMAGE`), and it returns to U-Boot in the normal world. U-Boot
  proper runs non-secure from then on: NAND, the env, Ethernet, the PWMs and
  `reset` all work there.
- **OP-TEE's memory.** It is 0x08400000-0x08648000, the range the vendor
  U-Boot keeps out of the kernel's banks. The NAND `u-boot.dtsi` names it
  (`/reserved-memory/optee@8400000`) beside the FIT entry, so a U-Boot
  without OP-TEE reserves nothing. `board_lmb_reserve()` keeps bootm's
  allocations out of it (bootm starts lmb without the devicetree), with
  LMB_NOMAP, the flag lmb's own pass over the node uses where it does see
  the devicetree (TFTP), so the two are one reservation. `ft_board_setup()` adds it to the
  kernel's devicetree as no-map, because OpenIPC's `mem=` replaces the
  memory banks. That function also makes an existing exact reservation
  no-map, and stops the boot if it cannot. With it in place the kernel
  reports 1046240K of 1048576K.
- **`openipc/rv1126_nand_config`** holds all of this, plus the PWM
  supplies. `build.sh` appends an optional `openipc/<die>_<flash>_config`,
  so the NOR image is as it was.
- **The CPU and NPU/VEPU supplies.** These are PWM regulators on PWM0/PWM1
  (`rv1126-openipc-nand.dts`). The kernel's pwm-regulator takes the PWM as
  it finds it; left off, the CPU hangs as the regulators probe. U-Boot sets
  both to 825 mV, the vendor U-Boot's `regulator-init-microvolt`
  (`DM_PWM`, `PWM_ROCKCHIP`, `DM_REGULATOR`, `REGULATOR_PWM`). The registers match the vendor's: a
  period of 120 ticks, duty 44 (vdd_arm) and 78 (vdd_logic, the 3250 ns the
  vendor Linux showed), inverse polarity.
- **Memory bus priorities.** Reset leaves the CPU at priority 2 and the
  video masters at 1. A 4K sensor (IMX415 3864x2192@30, 892 Mb/s on four
  lanes) then overflows the CIF's FIFO on the first frame (`csi fifo
  overflow`), and the ISP gets no second frame. `rv1126_bus_priorities()`
  (`rv11xx.c`, from `misc_init_r()`) writes the vendor SPL's table: CIF 2,
  CPU and the rest of the video path 1, the ISP's dynamic priority on. It
  first switches every power domain on and releases its bus, since the QoS
  registers abort while their domain is down. The kernel turns the unused
  domains off again and saves and restores the values (`pm_domains.c`).
  The 1944x1097 binned mode streamed without it.
- **The DDR blob's DFS parameters.** OP-TEE reads them at 0x00100000.
  Nothing in the SPL's path touches that address. A load there makes
  OP-TEE log `ddr_dfs_pre_init ... fsp_param error`.

The NOR image has no room for OP-TEE (256 KiB), so a NOR RV1126 cannot run
this kernel yet.

Started from the vendor U-Boot (non-secure, under OP-TEE), U-Boot proper
runs only through `bootm` of a legacy image (`-O linux -a/-e 0x600000`,
with any DTB). That path cleans and turns off the caches. `go` leaves
them on, and nothing is printed. The vendor clears the ATAGs before
`bootm`, so the DRAM size then falls back to 64 MiB.

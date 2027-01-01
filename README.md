# OpenIPC U-Boot for Fullhan

Mainline U-Boot v2022.10 with the OpenIPC boot layer, for Fullhan IP camera
SoCs and the FY01 recorders of Molchip, a Fullhan company. The upstream U-Boot documentation is in [`README`](README) and
`doc/`; the details of this port are in [`CLAUDE.md`](CLAUDE.md).

## Images

One NOR image per SoC, `u-boot-<soc>-nor.bin`:

| `<soc>` | Generation | CPU | DDR |
| --- | --- | --- | --- |
| `fh8852v200`, `fh8852v210` | FH885xV200 | ARM1176 | 64 MiB |
| `fh8856v200`, `fh8856v210` | FH885xV200 | ARM1176 | 128 MiB |
| `fh8858v200`, `fh8858v210` | FH885xV200 | ARM1176 | up to 256 MiB |
| `fh8652`, `fh8656`, `fh8658` | FH865x | Cortex-A7 | 64 / 128 / up to 256 MiB |
| `fh8852v201` | FH8852V201 (not an FH885xV200) | Cortex-A7 | 64 MiB |
| `fh8626v200` | FH8852V201 (not an FH8626V100) | Cortex-A7 | 64 MiB |
| `fh8852v100`, `fh8856v100` | FH885x V100 | ARM1176 | 64 / 128 MiB |
| `fh8626v100` | FH8626V100 | ARM1176 | 64 MiB |
| `fh8833v100` | FH8632 (FH8833) | ARM1176 | 64 MiB |
| `fy01` | Molchip FY01 (MC6630, MC6830) | 2 x Cortex-A7 | 256 / 512 MiB |

Each image holds the boot ROM's header, its DDR scripts, our own first stage
(`openipc/fullhan-spl`) on FH865x, FH885x V100, FH8852V201 and FH8626V200,
and U-Boot. Write it at flash offset 0 as it is; the environment is at
`0x40000`, the OpenIPC kernel at `0x50000`.

`fy01` has an image for each flash: `u-boot-fy01-nor.bin`, laid out as above,
and `u-boot-fy01-nand.bin` for SPI NAND with 2 KiB pages, whose boot
partition is 768 KiB, the environment at `0xC0000`, UBI after it at
`0x100000`. A strap on the board says which flash the SoC boots from. The
MC6850 (FY10P) is another SoC, with no image here.

## Build

Needs an ARM cross compiler (`arm-linux-gnueabi-` by default;
`CROSS_COMPILE` overrides it) and Python 3.

```sh
bash build.sh                     # every SoC above
bash build.sh fh8852v200          # a single SoC
bash build.sh fh8852v200 fh8652   # several
bash build.sh fy01-nand           # FY01's SPI NAND image
```

Images land in `output/` as `u-boot-<soc>-nor.bin` (`-nand.bin`); each SoC builds in
`output/build-<soc>-nor/`. The build prints how much of the 256 KiB boot
partition is left, and fails if the image would reach the environment.

## Install

From a running U-Boot with network (OpenIPC's environment):

```
setenv serverip <tftp server>
run ub                            # fetches u-boot-<soc>-nor.bin, writes it at 0
```

or with `sf write` of the file at offset 0, or with a programmer. SD card
and TFTP recovery work as on the other OpenIPC families. FY01 has no SD host:
its recovery medium is a USB stick.

FH8852V201 and FH8626V200 are one die with DDR of different timings, under
one package ID: the boot ROM would run the other's DDR script, so neither
image may be written to the other's camera.

## Status

These images have run only on qemu-hisilicon's Fullhan machines, except
`fh8852v201`, which has started on a camera as far as its prompt. Ethernet takes an external RMII PHY when one answers (V200 and
FH865x try it before the SoC's own PHY), and the DDR
scripts are carried as the cameras and SDKs have them. The first stage has
not run on an FH865x or FH885x V100 camera.

CI: `.github/workflows/ci.yml` calls `build-fullhan.yml` on the `openipc`
branch, which builds every SoC and boots each image twice under QEMU.

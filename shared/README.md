# shared/ — the OpenIPC layer, one copy for every SoC family

Every `openipc-<family>` branch used to carry its own copy of the OpenIPC boot
layer, and the copies drifted: 11 different `common/openipc.c` and 13
different `include/configs/openipc-common.h` across 13 branches, with fixes
landing on some and not on others. The files here are meant to be the only
copy. A change is made and reviewed here once, and every family builds with
it.

| File | What it is |
|---|---|
| `common/openipc.c` | SD/USB recovery, the firmware scan, the environment's upkeep, `fwfit` |
| `include/openipc.h` | its interface |
| `include/configs/openipc-common.h` | the default environment and the kernel command line |
| `openipc/common.config` | the Kconfig options the two above need, whatever the hardware |
| `include/openipc-spinand.h` | SPI NAND parts by ID (geometry, ECC status field) and an ONFI parameter-page parser, for a flash driver's fallback when its own table lacks the part; written by `gen-spinand.py` from mainline U-Boot's `drivers/mtd/nand/spi` (`shared/gen-spinand.py <tree>/drivers/mtd/nand/spi > shared/include/openipc-spinand.h`) |
| `include/openipc-spinor.h` | SPI NOR status register layout by JEDEC ID: which parts keep QE in SR2 (and take SR1 and SR2 as one two-byte WRSR), which have SR3's WPS, and which SR1 bits an unlock may clear without touching a QE in SR1; one rule for every family's unlock at probe; and the size by the capacity byte, the one place it is worked out |
| `include/openipc-spinor-bank.h` | SPI NOR over 16 MiB for drivers that send 3-byte addresses: splits read, write and erase at each 16 MiB and switches the chip's extended address register (C5h/C8h), which is 0 again after every operation; a chip without the register is held to its first 16 MiB. `tests/spinor-bank.c` checks it on the host |

The files sit at their U-Boot paths: a family's build lays `shared/` over its
tree before `make`, and puts `openipc/common.config` after its own config
fragments.

## The two rules

1. **No family in the shared files.** They name no SoC, no vendor and no
   driver option (`CONFIG_FMC_*`, `CONFIG_JZ_*`, `VENDOR_*`, ...). What
   differs comes in as `OPENIPC_*` parameters, listed at the top of
   `openipc-common.h`. A family sets them in its own header on its own branch
   (`include/configs/openipc-<family>.h`, or the SoC's config header), then
   includes `openipc-common.h` last.
2. **A new parameter gets its default in the shared header**, and a line in
   the list at its top. A shared change then never needs a matching change
   on thirteen branches.

Code that only one family can use (an image format, a first stage's layout)
belongs on that family's branch, behind one of the hooks: `OPENIPC_UBWRITE`,
`OPENIPC_ENV_EXTRA`, `OPENIPC_RETIRED_EXTRA`.

## What a family's branch keeps

- its parameters: `OPENIPC_VENDOR`, `OPENIPC_BASEADDR`, `OPENIPC_SFC`, and
  whatever of the optional ones is not the default (console, memory
  arguments, its own variables);
- `obj-$(CONFIG_OPENIPC) += openipc.o`, the `OPENIPC` Kconfig entry and the
  call of `openipc_helper()` from its board code;
- its config fragments, for the hardware.

What it gives up when it moves over: its copies of the shared files, and
the `tftp` alias in `cmd/net.c` (it is in `common/openipc.c` now; two
definitions do not link).

## State

`openipc-sigmastar` is the first family to build this way
(OpenIPC/u-boot#278): its branch has no copy of these files, its `build.sh`
lays `shared/` over the tree, and its parameters are in
`include/configs/openipc-sigmastar.h`. All 52 of its images build; the
default environments differ from the branch's own only where a fix arrives;
in qemu-bench ten of its machines take over an environment the earlier build
saved, replace the retired commands once and keep it; and ssc378de on an
empty flash fetches its firmware and boots it to the login as the released
U-Boot does.

`openipc-hisilicon` followed (OpenIPC/u-boot#292), its parameters in
`include/configs/openipc-hisilicon.h`: all 81 images build; the default
environments differ only where a fix arrives; in qemu-bench gk7205v200,
hi3516ev300 and hi3516cv300 fetch their firmware onto an empty flash and
boot it to the login, and on gk7205v200 an environment the earlier build
saved gets the retired commands replaced and keeps the rest.

`openipc-fullhan` came third (OpenIPC/u-boot#298), its parameters in
`include/configs/fullhan.h`. Its 13 images build, FH885xV200's with
`REGEX` off to make room. The default environments differ only where a
fix arrives. In qemu-bench, fh8852v200, fh8852v100 and fh8626v100 fetch
OpenIPC's release onto an empty flash and boot it to the login, and an
fh8852v200 environment the earlier build saved gets the retired commands
replaced and keeps the rest.

`openipc-ingenic` came fourth (OpenIPC/u-boot#321), the first MIPS family,
its parameters in `include/configs/ingenic-isvp.h`. Its 33 images build
(30 NOR, 3 SPI NAND). The default environments differ only where a fix
arrives. In qemu-bench, t20, t31n, t40n and t41n fetch OpenIPC's release
onto an empty flash and boot it to the login; a t31n environment the
earlier build saved gets the retired commands replaced and keeps the rest;
past the boot limit a served recovery script runs; and t40n's NAND image
installs a UBIFS rootfs and starts its kernel. Its boot counter and
ramoops are the top 36 KiB of `rmem` (32 KiB, then the counter's page,
as openipc-sigmastar's block). At bootm the kernel gets `rmem=` that much
shorter, in K, plus `bootcount=` and the `ramoops.` parameters, and the
firmware's `openipc-failsafe` clears the counter (OpenIPC/firmware#3201).

`openipc-novatek` came fifth (OpenIPC/u-boot#325), its parameters in
`include/configs/novatek.h`. Its 23 images build (NOR and SPI NAND, ARM and
AArch64). The default environments differ only where a fix arrives. In
qemu-bench, nt98566 fetches OpenIPC's release onto an empty NOR and boots
it to the login; an environment the earlier build saved gets the retired
commands replaced and keeps the rest; altbootcmd looks for both recovery
scripts, runs a served one, and else boots the failsafe; on SPI NAND a
UBIFS installs and its kernel starts; nt98323, nt98633 and nt98332 start.
Its boot counter and ramoops are the last 36 KiB of the DDR (32 KiB, then
the counter's page, as openipc-sigmastar's block), cut from the media pool.
U-Boot adds `bootcount=` and the `ramoops.` parameters to `/chosen/bootargs`,
and the firmware's `openipc-failsafe` clears the counter
(OpenIPC/firmware#3213).

`openipc-anyka` came sixth (OpenIPC/u-boot#329), its parameters in
`include/configs/anyka.h`. Its 10 images build, NOR only; U-Boot is not
packed there, and they keep 9 to 13 KiB of the 256 KiB boot partition. The
default environments differ only where a fix arrives. In qemu-bench,
ak3918ev300 and ak3918av100 fetch OpenIPC's release onto an empty NOR and
boot it to the login; an environment the earlier build saved gets the
retired commands replaced and keeps the rest; altbootcmd looks for both
recovery scripts and boots the failsafe, which gets its address. Its boot
counter and ramoops are the last 36 KiB of the DDR, as on openipc-novatek,
taken from Linux's `mem=` (64M becomes `65500K`), because the kernels'
`STRICT_DEVMEM` lets `bootcount-clear` write only outside Linux's RAM; EV200
keeps its kernel tree's (OpenIPC/firmware#3216).

`openipc-gk710x` came seventh (OpenIPC/u-boot#332), its parameters in
`include/configs/gk710x.h`, Goke's `bsbsize` through `OPENIPC_ENV_EXTRA`.
Its 4 images build, NOR only, and keep 14 to 24 KiB of the 256 KiB boot
partition. The default environments differ only where a fix arrives. In
qemu-bench, gk7102 and gk7102s fetch OpenIPC's release onto an empty NOR
and boot it to the login; an environment the earlier build saved gets the
retired commands replaced and keeps the rest; altbootcmd looks for both
recovery scripts and boots the failsafe, which gets its address. Its boot
counter is the last page of the DDR, in the top 64 KiB the kernel keeps
past the DSP for U-Boot's GPIO map, so Linux gives nothing up; U-Boot adds
`bootcount=` to the command line. The 3.4 kernels have no pstore, so there
is no ramoops (OpenIPC/firmware#3221).

`openipc-xm` came eighth (OpenIPC/u-boot#334), its parameters in
`include/configs/xm530.h`. Its 14 NOR images and the XM530V200 RAM build
build. The RAM build, which a camera's own U-Boot starts from DDR, keeps
the layer without a flash environment, `misc_init_r` or autoboot: its
fragment comes after `common.config`, and its `ubwrite` takes its limit
from `OPENIPC_ENV_OFFSET` (#336). The default environments differ only
where a fix arrives. In qemu-bench, xm510, xm530 and xm530v200 fetch
OpenIPC's release onto an empty NOR and boot it to the login; an
environment the earlier build saved gets the retired commands replaced
and keeps the rest; altbootcmd looks for both recovery scripts and boots
the failsafe, which gets its address. Its boot counter and ramoops are
the end of the DDR past the media zone (the counter alone on the XM510,
whose 3.0 kernel has no pstore ramoops); U-Boot names them on the command
line, and the firmware's `load_xiongmai` stops the zone there
(OpenIPC/firmware#3224).

`openipc-allwinner` came ninth (OpenIPC/u-boot#339), its parameters in
`include/configs/openipc-sunxi.h`, among them `OPENIPC_UBFILE` from the SoC
model, since V831 and V833 share their `PRODUCT_SOC`. Its 8 images (NOR
and SD card for V3s, V831, V833 and V851s) build; `common/Makefile` keeps
`openipc.o` out of the SPL, as on Ingenic and SigmaStar. The default
environments differ only where a fix arrives. In qemu-bench, v831 and
v833 fetch OpenIPC's release onto an empty NOR and boot it to the login,
and v851s boots it from the flash; an environment the earlier build saved
gets the retired commands replaced and keeps the rest; altbootcmd looks
for both recovery scripts and boots the failsafe, which gets its address. Its
boot counter and ramoops are 36 KiB past Linux's `mem=`, as on Anyka: at
the end of the DDR, or on V851s below the 4 MiB its kernel's tree reserves
for the E907 (OpenIPC/firmware#3237).

`openipc-grainmedia` came tenth (OpenIPC/u-boot#341), its parameters in
`include/configs/grainmedia.h` and `gm8126.h`: `OPENIPC_MEMARGS_HEAD` adds
the vendor kernel's `gmmem=`, and `osmem`/`gmmem` stay the board code's,
set from the DDR size. Its 3 images build; GM8135/GM8136 drop `REGEX` for
room, as Fullhan did. The default environments differ only where a fix
arrives. In qemu-bench, gm8136, gm8135s and gm8136s fetch OpenIPC's release
onto an empty NOR and boot it to the login; an environment the earlier
build saved gets the retired commands replaced and keeps the rest;
altbootcmd looks for both recovery scripts and boots the failsafe, which
gets its address. Its boot counter is the DDR's last page, with ramoops
below it on GM8126; `mem=` is left alone and the kernels reserve them
(OpenIPC/linux#492, #493), since GM8135/GM8136's Linux 3.3 boots only with
a `mem=` in whole MiB (OpenIPC/firmware#3239).

`openipc-axera` came eleventh (OpenIPC/u-boot#343), its parameters in
`include/configs/ax620e.h`, `ax620u.h` and `ax630c.h` (NOR, SPI NAND and
eMMC). Its own `fwglued` stays on the branch, in `board/axera/ax620u`: the
AX620U's `OPENIPC_UBWRITE` runs it to split an update into its first stage
and U-Boot, and `OPENIPC_RETIRED_EXTRA` retires the `ubwrite` it had before.
Its 5 images build; the AX620U drops what the AX620E already goes without
for room. The default environments differ only where a fix arrives, the
AX620E's NOR list gaining the `firmware` partition. In qemu-bench, ax620e
and ax620u fetch OpenIPC's release onto an empty flash and boot it to the
login, and ax630c boots its SD image; an environment the earlier build
saved gets the retired commands replaced and keeps the rest; altbootcmd
boots the failsafe, which gets its address; `run ub` on the AX620U writes
both stages and the new image starts. Its boot counter is the last page of
Linux's memory, reserved by U-Boot in the tree it hands the kernel, with
ramoops below it where that tree has none (OpenIPC/firmware#3241).

Rockchip's two branches came last: `openipc-rockchip` (RV1106/RV1103,
RV1103B, RV1126/RV1109; NOR and SPI NAND; OpenIPC/u-boot#348) and
`openipc-rk35xx` (RK3568, RK3588; eMMC and SD, mainline 2026.10;
OpenIPC/u-boot#349), their parameters in `include/configs/rv1106.h`,
`rv1103b.h`, `rv1126.h` and `openipc_rk35xx.h`. Every target's `.config`
is unchanged; the default environments differ only where a fix arrives,
the NOR list gaining the `firmware` partition. In qemu-bench every RV11xx
image passes the CI smoke test, and rv1106 (NOR, NAND) and rv1126 (NAND)
fetch OpenIPC's release onto an empty flash and boot it to the login; an
environment the earlier build saved gets the retired commands replaced
and keeps the rest. The RK35xx images are built only: qemu-bench has no
such machine. The boot counter is the last page of Linux's memory, of the
first DRAM bank on RK35xx, reserved by U-Boot in the tree it hands the
kernel (`no-map` on RK35xx, whose kernels have `STRICT_DEVMEM`), with
ramoops below it where that tree has none (OpenIPC/firmware#3246).

Every family builds with these files now. Nothing was run on a camera.

What the unified files bring to a family that lacked it:

- recovery reads the squashfs size from `bytes_used` (0x28), not the export
  table (0x58);
- `ubwrite`, `ukwrite` and `urwrite` on NOR write only an image that fits
  its partition; `ubwrite` no longer erases the environment;
- on NAND, `urwrite` (a script) and SD recovery take only a whole UBIFS
  image made for this flash, only if it fits, with 4 MiB of headroom beside
  an existing `rootfs_data`; recovery skips an image the volume already
  holds; `ubwrite` checks the size and the good blocks first. The checks
  are `fwfit`, which only answers: every write is a command in the
  environment that anyone can read and repeat;
- past the boot limit, `altbootcmd` first fetches and runs a recovery
  script from the server, `recovery-${machex}.scr` (this camera's, by its
  MAC) or else `recovery-${soc}.scr`, then clears the boot counter and
  starts over; with no script, the failsafe boot as before;
- a server that is not there costs seconds: `netretry=no`, `tftptimeout`
  and `tftptimeoutcountmax` in the environment, 5 ARP tries a second apart
  in the config; `tftpput` and the `tftp` alias on every family;
- the network console is built in: `run netcon` puts U-Boot's console on
  UDP 6666 to and from `${serverip}`, beside the serial one; past the
  boot limit `altbootcmd` turns its output on by itself (broadcast), input
  never; a first install on an empty flash leaves it off, unless it fails
  until the boot limit (no server): each failed try resets, and from then
  on the tries run with the console on;
- a model whose boot counter cannot work says so (`OPENIPC_BOOTLIMIT 0`)
  and never comes to `altbootcmd`; a saved limit of 2 is replaced, any
  other one a user set stays;
- a kernel that does not load leaves U-Boot at the prompt instead of
  resetting;
- SD recovery takes only this SoC's `*.img`;
- a saved environment's retired commands are replaced by today's;
- a U-Boot with nothing to fetch from stays at the prompt rather than
  resetting in a loop.

Two things about U-Boot's shell that the scripts are written around:

- `ubi create` reports "no space" as a negative errno, which the shell
  takes for `exit`. A script stops there whatever its `if` says, and
  `run_command()` returns success. Every earlier `urwrite`, and the C
  recovery, removed the old rootfs and then stopped at the first volume
  that did not fit. `urwrite` now asks `fwfit free` before each create;
  recovery works the sizes out from the UBI device.
- `a && b || c` skips `c` when `a` fails: there is no precedence between
  the two. Write two `if`s.

And one about its network console, which the layer turns on: a line
printed while `eth_init()` runs makes the console start the device itself,
from inside that `eth_init()`, and halt it under it, so the network stops
working until the next init. A family whose Ethernet driver prints while
it starts (Ingenic's `jz_init()`) needs `eth_init()` not to be entered
again while it runs, nor the device halted under it, as `net/eth_legacy.c`
has it on `openipc-ingenic`, `openipc-anyka`, `openipc-gk710x`, `openipc-xm`
and `openipc-grainmedia` (their
DesignWare drivers print the link while they start).

Not here on purpose: Axera's `fwglued` (its image format), which stays on
`openipc-axera` behind `OPENIPC_UBWRITE`.

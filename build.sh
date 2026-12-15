#!/bin/sh
#
# Build U-Boot for the SoCs named on the command line, or for every
# supported SoC when invoked without arguments. Failures are collected:
# every requested SoC is attempted and the script exits non-zero if any
# of them failed.

# OPENIPC_SHARED (below) may be relative to where the script was started.
# Not CDPATH's: it would find the name elsewhere and cd would print it too.
if [ -n "${OPENIPC_SHARED}" ]; then
    OPENIPC_SHARED=$(CDPATH= cd "${OPENIPC_SHARED}" && pwd) ||
        { echo "OPENIPC_SHARED: no such directory" >&2; exit 1; }
fi

cd "$(dirname "$0")"

export ARCH=arm
export CROSS_COMPILE=${CROSS_COMPILE:-arm-linux-gnueabi-}
# The NVR dies' U-Boot is an AArch64 one (Debian/Ubuntu: gcc-aarch64-linux-gnu)
CROSS_COMPILE_A64=${CROSS_COMPILE_A64:-aarch64-linux-gnu-}
# The loader is bare-metal code linked against Novatek's libraries:
# a bare-metal toolchain if there is one, else U-Boot's
if [ -z "${LOADER_CROSS_COMPILE}" ]; then
    if command -v arm-none-eabi-gcc >/dev/null; then
        LOADER_CROSS_COMPILE=arm-none-eabi-
    else
        LOADER_CROSS_COMPILE=${CROSS_COMPILE}
    fi
fi

BOOT_SRCDIR=$(pwd)

mkdir -p output

# The OpenIPC layer -- common/openipc.c, include/openipc.h, the default
# environment in include/configs/openipc-common.h and the options they need
# in openipc/common.config -- is one copy for every SoC family: shared/ on
# the openipc branch. It is not in this tree; lay it over before building.
# OPENIPC_SHARED_REF names another revision of it, OPENIPC_SHARED a
# directory to take it from instead (a checkout's shared/).
overlay_shared() {
    # The last run's copies go first: if this one fails to bring the files,
    # there are none, not stale ones
    rm -f common/openipc.c include/openipc.h include/openipc-spinand.h \
        include/configs/openipc-common.h openipc/common.config
    if [ -n "${OPENIPC_SHARED}" ]; then
        echo "OpenIPC layer: ${OPENIPC_SHARED}"
        tar -C "${OPENIPC_SHARED}" -cf - common include openipc | tar -xf -
    else
        ref=${OPENIPC_SHARED_REF:-openipc}
        # Not --depth 1: in a full clone that would mark the fetched commit
        # as where history ends. The openipc branch is small. A fork that
        # lacks the branch gets it from OpenIPC's repository.
        from=origin
        git fetch -q origin "${ref}" || {
            from=https://github.com/OpenIPC/u-boot.git
            git fetch -q "${from}" "${ref}"
        } || return 1
        echo "OpenIPC layer: ${ref} at $(git rev-parse FETCH_HEAD) from ${from}"
        git archive FETCH_HEAD shared/common shared/include shared/openipc |
            tar -xf - --strip-components=1
    fi
    [ -f common/openipc.c ] && [ -f include/openipc.h ] &&
        [ -f include/configs/openipc-common.h ] && [ -f openipc/common.config ]
}

overlay_shared || { echo "cannot get the shared OpenIPC layer" >&2; exit 1; }

# Concatenate the config fragments into the build directory's .config;
# later fragments override earlier ones, and the shared layer's come last.
mkconfig() {
    builddir=$1
    shift
    mkdir -p "${builddir}"
    cat "$@" openipc/common.config > "${builddir}/.config"
}

# The SDK's loader of a die (board/novatek/<die>/loader), built in a copy:
# its make system writes into its tree. The rest are its make variables
# (CHIP=, DRAM1_CLK=, ...).
build_loader() {
    loaderdir=$1
    die=$2
    shift 2

    rm -rf "${loaderdir}"
    cp -a "${BOOT_SRCDIR}/board/novatek/${die}/loader" "${loaderdir}"
    if [ "${FLASH}" = nand ]; then
        python3 "${BOOT_SRCDIR}/openipc/nvt-nand-ids.py" \
            "${BOOT_SRCDIR}/include/openipc-spinand.h" \
            >"${loaderdir}/LibExt/LIBExt_src/Ctrl_Flow/openipc_nand_ids.h" ||
            return 1
    fi
    if ! make -C "${loaderdir}/MakeCommon" release \
            CROSS_COMPILE="${LOADER_CROSS_COMPILE}" "$@" \
            >"${loaderdir}.log" 2>&1 </dev/null; then
        tail -n 30 "${loaderdir}.log" >&2
        return 1
    fi
}

# Novatek NA51089, NA51055 / NA51084, NA51068,
# NS02501: the mask ROM starts the loader, which trains the DDR, reads the device tree at 0x10000 and
# unpacks U-Boot from 0x20000 to its link address. The NS02501 trees are
# packed too (nvt-image.py --fdt-lzma).
# FLASH (env, default nor): nand for the SPI NAND image, u-boot-<soc>-nand.bin
# (openipc/nand_config, openipc/<soc>-nand.dts, a loader with
# STORAGEINT=NandSpi).
#   build_nvt <soc> <loader die> <chip> [loader make variables...]
build_nvt() {
    soc=$1
    die=$2
    chip=$3
    shift 3
    flash=${FLASH:-nor}
    builddir=${BOOT_SRCDIR}/output/build-${soc}-${flash}
    loaderdir=${BOOT_SRCDIR}/output/build-${soc}-${flash}-loader
    # The binary is named after the part (LD98533A for CHIP 533QD)
    part=$(echo "${chip}" | cut -c1-3)
    loader=${loaderdir}/Project/Model/Loader${chip}_Data/Release/LD98${part}A.bin
    image_opts=
    [ "${die}" = ns02501 ] && image_opts=--fdt-lzma
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"
    dts=openipc/${soc}.dts
    configs="openipc/openipc_config openipc/${soc}_config"
    if [ "${flash}" = nand ]; then
        dts=openipc/${soc}-nand.dts
        configs="${configs} openipc/nand_config"
        image_opts="${image_opts} --nand"
        set -- "$@" STORAGEINT=NandSpi
    fi

    rm -rf "${builddir}"
    mkconfig "${builddir}" ${configs} && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null && \
    make ${make_opts} scripts_dtc </dev/null >/dev/null || return 1

    "${builddir}/scripts/dtc/dtc" -q -I dts -O dtb \
        -o "${builddir}/${soc}.dtb" "${dts}" || return 1
    build_loader "${loaderdir}" "${die}" CHIP="${chip}" "$@" || return 1

    text=$(sed -n 's/^CONFIG_SYS_TEXT_BASE=//p' "${builddir}/.config")
    # The recovery set, for a board whose flash has no valid loader
    # (openipc/nvt-image.py, CLAUDE.md): what the ROM takes by TFTP or
    # serial, under the names the ROM and the loaders use
    recovery=output/recovery-${soc}-${flash}
    rm -rf "${recovery}"
    mkdir -p "${recovery}"
    python3 openipc/nvt-image.py ${image_opts} \
        --pack "${recovery}/FW98${part}T.BIN" "${loader}" \
        "${builddir}/${soc}.dtb" "${builddir}/u-boot.bin" "${text}" \
        "output/u-boot-${soc}-${flash}.bin" || return 1
    # (build_loader sets loaderdir)
    base=${loaderdir}
    build_loader "${base}-eth" "${die}" CHIP="${chip}" "$@" \
        STORAGEEXT=Eth || return 1
    cp "${base}-eth/Project/Model/Loader${chip}_Data/Release/loader.bin" \
        "${recovery}/loader.bin" || return 1
    # NA51055's SDK has no UART loader
    [ "${die}" = na51055 ] && return 0
    build_loader "${base}-uart" "${die}" CHIP="${chip}" "$@" \
        STORAGEEXT=Uart || return 1
    cp "${base}-uart/Project/Model/Loader${chip}_Data/Release/LD98${part}A.bin" \
        "${recovery}/wrloader.bin"
}

# Novatek NA51090, AArch64: the board's loader and BL31 stay, the image
# is U-Boot's slot alone (openipc/nvt-nvr-image.py). FLASH is nor or nand,
# LAYOUT where the boards have their tree and U-Boot, and the boot area.
build_nvr() {
    soc=$1
    flash=$2
    layout=$3
    builddir=${BOOT_SRCDIR}/output/build-${soc}-${flash}
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc) CROSS_COMPILE=${CROSS_COMPILE_A64}"

    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/${soc}_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    text=$(sed -n 's/^CONFIG_SYS_TEXT_BASE=//p' "${builddir}/.config")
    python3 openipc/nvt-nvr-image.py "${soc}" "${builddir}/u-boot.bin" \
        "${text}" "output/u-boot-${soc}-${flash}.bin" || return 1

    # For the emulator's stand-in loader (CI): no loader, a plain tree and
    # the slot where the boards have theirs, as a boot area image
    make ${make_opts} scripts_dtc </dev/null >/dev/null &&
    "${builddir}/scripts/dtc/dtc" -q -I dts -O dtb \
        -o "${builddir}/${soc}.dtb" "openipc/${soc}.dts" || return 1
    python3 - "${builddir}/${soc}.dtb" "output/u-boot-${soc}-${flash}.bin" \
        "output/u-boot-${soc}-qemu.bin" ${layout} <<'EOF'
import sys
fdt, slot, size = (int(x, 0) for x in sys.argv[4:7])
img = bytearray(b'\xff' * size)
dtb = open(sys.argv[1], 'rb').read()
ub = open(sys.argv[2], 'rb').read()
if fdt + len(dtb) > slot or slot + len(ub) > size:
    sys.exit('qemu image: tree %d B at 0x%x, U-Boot %d B at 0x%x, in 0x%x'
             % (len(dtb), fdt, len(ub), slot, size))
img[fdt:fdt + len(dtb)] = dtb
img[slot:slot + len(ub)] = ub
open(sys.argv[3], 'wb').write(img)
EOF
}

# Novatek NA51103 (Xiongmai's FW98331A, AArch32; FW98332A, AArch64 behind
# its BL31): U-Boot behind the board's loader, carried in
# board/novatek/na511xx/loader, as one image from flash 0
# (openipc/nvt-nvr-image.py). CROSS is the toolchain for U-Boot.
build_nvr_loader() {
    soc=$1
    cross=$2
    builddir=${BOOT_SRCDIR}/output/build-${soc}-nor
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc) CROSS_COMPILE=${cross}"
    loader=board/novatek/na511xx/loader/FW98${soc#nt98}A.bin

    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/${soc}_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    text=$(sed -n 's/^CONFIG_SYS_TEXT_BASE=//p' "${builddir}/.config")
    python3 openipc/nvt-nvr-image.py --loader "${loader}" "${soc}" \
        "${builddir}/u-boot.bin" "${text}" "output/u-boot-${soc}-nor.bin"
}

build_soc() {
    soc=$1
    case "${soc}" in
        # The DDR clocks of Xiongmai's loaders for the NT98562 / NT98566,
        # and of the SDK's prebuilt LD98560A / LD98561A. The DDR of the
        # 561/562/566 is in the package: Configram560 writes its
        # parameters from its own tables for -package=561/562/566, and the
        # ConfigRam/<chip>/*.ini path the make system names, which does not
        # exist, is not read (a 560 profile of any clock and size gives
        # the same loader). The NT98560's DDR is on the board: its profile
        # is ConfigRam/560/51089A_DRAM1_<clock>_<size in Mbit>.ini, the
        # SDK's 933 MHz, 4 Gbit.
        nt98560)
            build_nvt "${soc}" na51089 560 DRAM1_CLK=933 SDRAM_SIZE=4096 ;;
        nt98561)
            build_nvt "${soc}" na51089 561 DRAM1_CLK=522 ;;
        nt98562)
            build_nvt "${soc}" na51089 562 DRAM1_CLK=666 ;;
        nt98566)
            build_nvt "${soc}" na51089 566 DRAM1_CLK=933 ;;
        # The NT9852x loader (MakeConfig.txt's tables). The NT98522 and
        # NT98523 have their DDR1 in the package (512 Mbit, 1 Gbit, at
        # 933 MHz), and no DDR2 here: the SDK board's external one is not
        # every board's. The others' DDR is on the board: the SDK
        # boards' 4 Gbit dies, DDR3 at 933 MHz (NT98520: DDR1 only;
        # NT98525: DDR1 and DDR2) or 1066 MHz (NT98528/529, the 528 model).
        # The 528 model's loader fills its 64 KiB with the LZMA decoder
        # only without its own SD card update (FW98528A.bin from a card);
        # U-Boot's recovery from SD is OpenIPC's.
        nt98520)
            build_nvt "${soc}" na51055 520 DRAM1_CLK=933 SDRAM_SIZE=4096 ;;
        nt98522|nt98523)
            build_nvt "${soc}" na51055 "${soc#nt98}" DRAM2_CLK=0 \
                SDRAM2_SIZE=0 ;;
        # On SPI NAND its loader is 1.7 KiB past its 32 KiB with its SD
        # card update, as the 528 model's with the LZMA decoder: without.
        nt98525)
            build_nvt "${soc}" na51055 525 DRAM1_CLK=933 SDRAM_SIZE=4096 \
                DRAM2_CLK=933 SDRAM2_SIZE=4096 \
                ${FLASH:+$([ "${FLASH}" = nand ] && echo STORAGEEXT=NONE)} ;;
        nt98528|nt98529)
            # A Linux toolchain's build of the 528 flow stops after the
            # DDR training (arm-linux-gnueabi 12/13 under qemu-hisilicon's
            # nt98528); a bare-metal one's (arm-none-eabi 13.2, the SDK's
            # Linaro 6.4 arm-eabi) boots.
            case "${LOADER_CROSS_COMPILE}" in
                *-linux-*)
                    echo "${soc}: its loader needs a bare-metal toolchain" \
                        "(arm-none-eabi-), not ${LOADER_CROSS_COMPILE}" >&2
                    return 1 ;;
            esac
            build_nvt "${soc}" na51055 "${soc#nt98}" MODEL=EMU_EVB_528 \
                DRAM1_CLK=1066 SDRAM_SIZE=4096 DRAM2_CLK=1066 \
                SDRAM2_SIZE=4096 STORAGEEXT=NONE ;;
        # The NS02501 loader (ns02501_ldr). CHIP is the package
        # (ModelConfig_EMU_EVB.txt): QB..QD, BC..BE, the last letter the
        # DDR's size (B 512 Mbit, C 1 Gbit, D 2 Gbit, E 4 Gbit), whose
        # parameters Configram533 has itself (there is no ConfigRam
        # directory). The SDK's boards are the 532BD and 533QD, 2 Gbit at
        # its default 1066 MHz. Another package is the same U-Boot with a
        # loader built for its CHIP (and NVT_DDR_SIZE to match).
        nt98532)
            build_nvt "${soc}" ns02501 532BD DRAM1_CLK=1066 ;;
        nt98533)
            build_nvt "${soc}" ns02501 533QD DRAM1_CLK=1066 ;;
        # The NVRs: NA51103 on SPI NOR (OpenIPC's layout, the board's
        # loader and U-Boot from 0 to the environment at 0x40000; the
        # loader has no source in any SDK), NA51090 on SPI NAND (the SDK's,
        # env and UBI after it)
        nt98331)
            build_nvr_loader "${soc}" "${CROSS_COMPILE}" ;;
        nt98332)
            build_nvr_loader "${soc}" "${CROSS_COMPILE_A64}" ;;
        nt98633)
            build_nvr "${soc}" nand "0x40000 0xc0000 0x1a0000" ;;
        # NA51068: the SDK's NAND models with the SPI NOR, its own DDR
        # profile each (board/novatek/na51068/loader/Project/Model):
        # NT98321 one DDR3 die of 1, 2 or 4 Gb at 800 MHz, set up for
        # the largest and measured by U-Boot (128, 256 or 512 MiB);
        # NT98323 one 4 Gb DDR4 die at 1200 MHz, as the SDK's
        # cfg_98323_DDR4_4GX1_NOR_EVB.
        nt98321)
            build_nvt "${soc}" na51068 321 MODEL=321_DDR3_X16_NOR ;;
        nt98323)
            build_nvt "${soc}" na51068 323 MODEL=323_DDR4_4GX1_NOR_EVB ;;
        *)
            echo "unsupported SoC: ${soc}" >&2
            return 1 ;;
    esac
}

# A board that keeps its vendor loader and U-Boot runs this one as a second
# stage (NVT_SECOND_STAGE): the vendor U-Boot loads it as a legacy uImage from
# its kernel partition. The target <soc>-<board> builds the SoC's NAND
# configuration with openipc/<soc>-<board>_config on top and packs it, at
# CONFIG_SYS_TEXT_BASE, into output/u-boot-<soc>-<board>.bin. No loader or
# device tree is built; the board keeps its own.
build_second_stage() {
    soc=$1
    board=$2
    builddir=${BOOT_SRCDIR}/output/build-${soc}-${board}
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/${soc}_config \
        openipc/nand_config openipc/${soc}-${board}_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    text=$(sed -n 's/^CONFIG_SYS_TEXT_BASE=//p' "${builddir}/.config")
    "${builddir}/tools/mkimage" -A arm -O linux -T kernel -C none \
        -a "${text}" -e "${text}" -n "OpenIPC U-Boot ${board}" \
        -d "${builddir}/u-boot.bin" "output/u-boot-${soc}-${board}.bin" \
        >/dev/null
}

# The cameras that also boot from SPI NAND: <soc>-nand builds
# u-boot-<soc>-nand.bin (the NT98633 is SPI NAND only, as nt98633)
NAND_SOCS="nt98560 nt98562 nt98566 nt98525"
SECOND_STAGE_BOARDS="nt98566-reolink-566sd664m5mp"
ALL_SOCS="nt98560 nt98561 nt98562 nt98566 nt98520 nt98522 nt98523 nt98525 nt98528 nt98529 nt98532 nt98533 nt98321 nt98323 nt98331 nt98332 nt98633"
for soc in ${NAND_SOCS}; do
    ALL_SOCS="${ALL_SOCS} ${soc}-nand"
done
ALL_SOCS="${ALL_SOCS} ${SECOND_STAGE_BOARDS}"

SOCS="$@"
[ -z "${SOCS}" ] && SOCS="${ALL_SOCS}"

rc=0
for target in ${SOCS}; do
    FLASH=
    soc=${target}
    case " ${SECOND_STAGE_BOARDS} " in
        *" ${target} "*)
            build_second_stage "${target%%-*}" "${target#*-}" ||
                { echo "build failed for ${target}" >&2; rc=1; }
            continue ;;
    esac
    case "${target}" in
        *-nand)
            soc=${target%-nand}
            case " ${NAND_SOCS} " in
                *" ${soc} "*) FLASH=nand ;;
                *) echo "no SPI NAND build for ${soc}" >&2
                   rc=1; continue ;;
            esac ;;
    esac
    build_soc "${soc}" || { echo "build failed for ${target}" >&2; rc=1; }
done
FLASH=

exit ${rc}

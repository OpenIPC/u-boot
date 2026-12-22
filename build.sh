#!/bin/sh
#
# Build U-Boot for the SoCs named on the command line, or for every
# supported SoC when invoked without arguments. Failures are collected:
# every requested SoC is attempted and the script exits non-zero if any
# of them failed.
#
# Each SoC gives output/u-boot-<soc>-emmc.bin, written at 0 of the eMMC
# (or, from 32 KiB on, of an SD card: the first 32 KiB, zeros, are where a
# card keeps its partition table):
#   0x0       32 KiB of zeros
#   0x8000    the Rockchip loader: rkbin's DDR init and mainline's SPL
#             (idbloader, mkimage -T rksd), which the boot ROM runs
#   0x800000  u-boot.itb: rkbin's BL31 and U-Boot with its device tree,
#             which the SPL loads (CONFIG_SYS_MMCSD_RAW_MODE_U_BOOT_SECTOR)
# all before the environment at CONFIG_ENV_OFFSET (0xfc0000).
#
# "build.sh <soc> ramboot" builds instead the images for a RAM boot over
# USB from the boot ROM's maskrom mode, which write nothing to the board
# (openipc/ramboot_config): output/u-boot-<soc>-usb471.bin (the DDR
# init) and -usb472.bin (the SPL and u-boot.itb), e.g.
#   rkusbboot u-boot-rk3588-usb471.bin u-boot-rk3588-usb472.bin
#
# The SoC's board is mainline's defconfig of it; openipc/openipc_config
# and openipc/<soc>_config add the OpenIPC layer, the environment and the
# boot logo.
#
# Blobs (rkbin, openipc/; openipc/rkbin-LICENSE allows redistribution):
# the DDR init (ROCKCHIP_TPL) and BL31 (TF-A, BL31). Nothing else in the
# image is binary-only.

# OPENIPC_SHARED (below) may be relative to where the script was started.
# Not CDPATH's: it would find the name elsewhere and cd would print it too.
if [ -n "${OPENIPC_SHARED}" ]; then
    OPENIPC_SHARED=$(CDPATH= cd "${OPENIPC_SHARED}" && pwd) ||
        { echo "OPENIPC_SHARED: no such directory" >&2; exit 1; }
fi


cd "$(dirname "$0")"

export ARCH=arm
export CROSS_COMPILE=${CROSS_COMPILE:-aarch64-linux-gnu-}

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
    rm -f common/openipc.c include/openipc.h include/openipc-spinor.h \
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

# The image's first 32 KiB: the boot ROM reads the loader from sector 64
LOADER_OFFSET=0x8000

# <soc>: the mainline board defconfig
board_defconfig() {
    case "$1" in
        rk3588) echo orangepi-5-plus-rk3588_defconfig ;;
        rk3568) echo nanopi-r5c-rk3568_defconfig ;;
    esac
}

# <soc>: rkbin's DDR init and BL31
ddr_blob() {
    case "$1" in
        rk3588) echo openipc/rk3588_ddr_lp4_2112MHz_lp5_2400MHz_v1.24.bin ;;
        rk3568) echo openipc/rk3568_ddr_1560MHz_v1.26.bin ;;
    esac
}

bl31_blob() {
    case "$1" in
        rk3588) echo openipc/rk3588_bl31_v1.56.elf ;;
        rk3568) echo openipc/rk3568_bl31_v1.46.elf ;;
    esac
}

config_value() {
    sed -n "s/^CONFIG_$2=\(.*\)/\1/p" "$1"
}

build_soc() {
    soc=$1
    kind=$2
    defconfig=$(board_defconfig "${soc}")
    [ -n "${defconfig}" ] || { echo "${soc}: not a supported SoC" >&2; return 1; }
    builddir=output/build-${soc}${kind:+-${kind}}
    rm -rf "${builddir}"
    mkdir -p "${builddir}"
    {
        cat "configs/${defconfig}" openipc/openipc_config \
            "openipc/${soc}_config"
        [ "${kind}" = ramboot ] && cat openipc/ramboot_config
        echo "CONFIG_PRODUCT_SOC=\"${soc}\""
        cat openipc/common.config
    } > "${builddir}/.config"
    make O="${builddir}" olddefconfig </dev/null >/dev/null || return 1
    make O="${builddir}" -j"$(nproc)" \
        BL31="$(pwd)/$(bl31_blob "${soc}")" \
        ROCKCHIP_TPL="$(pwd)/$(ddr_blob "${soc}")" </dev/null || return 1

    if [ "${kind}" = ramboot ]; then
        for n in 471 472; do
            cp "${builddir}/u-boot-rockchip-usb${n}.bin" \
                "output/u-boot-${soc}-usb${n}.bin" || return 1
        done
        printf '%s: output/u-boot-%s-usb471.bin, -usb472.bin (RAM boot)\n' \
            "${soc}" "${soc}"
        return 0
    fi

    bin=${builddir}/u-boot-rockchip.bin
    [ -f "${bin}" ] || { echo "${soc}: no u-boot-rockchip.bin" >&2; return 1; }
    env_offset=$(config_value "${builddir}/.config" ENV_OFFSET)
    end=$((LOADER_OFFSET + $(stat -c %s "${bin}")))
    if [ "${end}" -gt $((env_offset)) ]; then
        printf '%s: the image ends at 0x%x, past the environment (%s)\n' \
            "${soc}" "${end}" "${env_offset}" >&2
        return 1
    fi
    out=output/u-boot-${soc}-emmc.bin
    head -c $((LOADER_OFFSET)) /dev/zero > "${out}"
    cat "${bin}" >> "${out}"
    printf '%s: %s, %d bytes (loader at 0x%x, ends at 0x%x)\n' \
        "${soc}" "${out}" "${end}" $((LOADER_OFFSET)) "${end}"
}

ALL_SOCS="rk3588 rk3568"

KIND=
SOCS=
for arg in "$@"; do
    case "${arg}" in
        ramboot) KIND=ramboot ;;
        *) SOCS="${SOCS} ${arg}" ;;
    esac
done
[ -z "${SOCS}" ] && SOCS="${ALL_SOCS}"

rc=0
for soc in ${SOCS}; do
    build_soc "${soc}" "${KIND}" || { echo "build failed for ${soc}" >&2; rc=1; }
done

exit ${rc}

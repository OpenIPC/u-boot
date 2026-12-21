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

BOOT_SRCDIR=$(pwd)

# The boot partition: the environment starts at 0x40000. On an SD card
# the image starts at 8 KiB and must end before the first partition at
# 1 MiB; the NOR limit is the tighter.
BOOT_PART_SIZE=262144
# U-Boot proper's offset in the image, where the SPL reads it from
UBOOT_OFFSET=32768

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

# Concatenate the config fragments into the build directory's .config;
# later fragments override earlier ones, and the shared layer's come last.
mkconfig() {
    builddir=$1
    shift
    mkdir -p "${builddir}"
    cat "$@" openipc/common.config > "${builddir}/.config"
}

# Allwinner V831/V833: the boot ROM loads the SPL (eGON.BT0) into SRAM,
# from SPI NOR offset 0 ("nor") or SD card sector 16 ("mmc"); the SPL
# brings up the DDR and unpacks U-Boot, an LZMA-compressed legacy image,
# from 0x8000 after itself to its link address.
build_v83x() {
    soc=$1
    kind=$2
    builddir=${BOOT_SRCDIR}/output/build-${soc}-${kind}
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"
    out=output/u-boot-${soc}-${kind}.bin
    fragments="openipc/openipc_config openipc/${soc}_config"
    [ "${kind}" = mmc ] && fragments="${fragments} openipc/mmc_config"

    rm -rf "${builddir}"
    mkconfig "${builddir}" ${fragments} && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    spl=${builddir}/spl/sunxi-spl.bin
    if [ "$(stat -c %s "${spl}")" -gt ${UBOOT_OFFSET} ]; then
        echo "${soc}: SPL larger than ${UBOOT_OFFSET} bytes" >&2
        return 1
    fi

    # V831/V833 on NOR: an eGON image as long as the vendor's boot0
    # (32 KiB, the length booted on silicon); mkimage pads only to 8 KiB
    case "${soc}-${kind}" in
        v831-nor|v833-nor)
            splbin=${builddir}/spl/u-boot-spl.bin
            { cat "${splbin}"
              head -c $((UBOOT_OFFSET - 0x60 - $(stat -c %s "${splbin}"))) \
                  /dev/zero | tr '\0' '\377'; } > "${splbin}.pad" || return 1
            "${builddir}/tools/mkimage" -A arm -T sunxi_egon \
                -a "$(sed -n 's/^CONFIG_SPL_TEXT_BASE=//p' "${builddir}/.config")" \
                -n "$(sed -n 's/^CONFIG_DEFAULT_DEVICE_TREE="\(.*\)"$/\1/p' \
                      "${builddir}/.config")" \
                -d "${splbin}.pad" "${spl}" >/dev/null || return 1
            ;;
    esac

    text=$(sed -n 's/^CONFIG_SYS_TEXT_BASE=//p' "${builddir}/.config")
    xz --format=lzma -9 -c "${builddir}/u-boot.bin" \
        > "${builddir}/u-boot.bin.lzma" || return 1
    "${builddir}/tools/mkimage" -A arm -O u-boot -T firmware -C lzma \
        -a "${text}" -e "${text}" -n "U-Boot ${soc}" \
        -d "${builddir}/u-boot.bin.lzma" "${builddir}/u-boot-lzma.img" \
        >/dev/null || return 1

    # SPL, padded with 0xff to U-Boot's offset, then U-Boot
    { cat "${spl}"
      head -c $((UBOOT_OFFSET - $(stat -c %s "${spl}"))) /dev/zero | \
          tr '\0' '\377'
      cat "${builddir}/u-boot-lzma.img"; } > "${out}" || return 1

    size=$(stat -c %s "${out}")
    if [ "${size}" -gt ${BOOT_PART_SIZE} ]; then
        echo "${soc}: ${out} is ${size} bytes, over the" \
             "${BOOT_PART_SIZE}-byte boot partition" >&2
        rm -f "${out}"
        return 1
    fi
    echo "${out}: ${size} bytes"
}

build_soc() {
    soc=$1
    case "${soc}" in
        v3s|v831|v833|v851s)
            build_v83x "${soc}" nor && build_v83x "${soc}" mmc ;;
        *)
            echo "unsupported SoC: ${soc}" >&2
            return 1 ;;
    esac
}

ALL_SOCS="v3s v831 v833 v851s"

SOCS="$@"
[ -z "${SOCS}" ] && SOCS="${ALL_SOCS}"

rc=0
for soc in ${SOCS}; do
    build_soc "${soc}" || { echo "build failed for ${soc}" >&2; rc=1; }
done

exit ${rc}

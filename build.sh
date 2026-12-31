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
        include/openipc-spinor-bank.h include/openipc-spinand.h \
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

# Fullhan: the boot ROM runs the DDR script listed in the flash header,
# then loads the header's first-stage record -- U-Boot itself, or on FH865x
# and FH885x V100 the vendor's ramboot, on FH8852V201 and FH8626V200
# openipc/fullhan-spl,
# which load U-Boot -- and starts it.
# fullhan-image.py lays the header, its DDR scripts, the ramboot and
# U-Boot out in the boot partition, from openipc/<generation>.boot.
build_fullhan() {
    soc=$1
    boot=$2
    builddir=${BOOT_SRCDIR}/output/build-${soc}-nor
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/${soc}_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    if grep -q '^stage .*file=fullhan-spl$' "openipc/${boot}.boot"; then
        make -C openipc/fullhan-spl OUT="${builddir}/fullhan-spl" \
            SOC="$(echo "${soc}" | tr a-z A-Z)" || return 1
    fi

    text=$(sed -n 's/^CONFIG_SYS_TEXT_BASE=//p' "${builddir}/.config")
    env=$(sed -n 's/^CONFIG_ENV_OFFSET=//p' "${builddir}/.config")
    python3 openipc/fullhan-image.py "openipc/${boot}.boot" \
        "${builddir}/u-boot.bin" "${text}" "${env}" \
        "output/u-boot-${soc}-nor.bin" "${builddir}/fullhan-spl/spl.bin"
}

# FY01 (MC6630, MC6830), Molchip's: the mask ROM loads a first stage of our
# own, board/fullhan/fy01boot, which sets up the DDR and loads U-Boot.
build_fy01() {
    medium=$1
    limit=$2
    builddir=${BOOT_SRCDIR}/output/build-fy01-${medium}
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/fy01_config openipc/fy01-${medium}_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null && \
    mkdir -p "${builddir}/fy01boot" && \
    make -C board/fullhan/fy01boot O="${builddir}/fy01boot" || return 1

    python3 openipc/fy01-image.py "${medium}" \
        "${builddir}/fy01boot/fy01boot.bin" "${builddir}/u-boot.bin" \
        "${limit}" "output/u-boot-fy01-${medium}.bin"
}

build_soc() {
    soc=$1
    case "${soc}" in
        fh8852v200|fh8856v200|fh8858v200|fh8852v210|fh8856v210|fh8858v210)
            build_fullhan "${soc}" fh885xv200 ;;
        fh8652|fh8656|fh8658)
            build_fullhan "${soc}" fh865x ;;
        fh8852v201)
            build_fullhan "${soc}" fh8852v201 ;;
        fh8626v200)
            build_fullhan "${soc}" fh8626v200 ;;
        fh8852v100|fh8856v100)
            build_fullhan "${soc}" fh885xv100 ;;
        fh8626v100)
            build_fullhan "${soc}" fh8626v100 ;;
        fh8833v100)
            build_fullhan "${soc}" fh8632 ;;
        fy01)
            build_fy01 nor 0x40000 ;;
        fy01-nand)
            build_fy01 nand 0xc0000 ;;
        *)
            echo "unsupported SoC: ${soc}" >&2
            return 1 ;;
    esac
}

ALL_SOCS="fh8852v200 fh8856v200 fh8858v200 fh8852v210 fh8856v210 fh8858v210
fh8652 fh8656 fh8658 fh8852v201 fh8626v200 fh8852v100 fh8856v100 fh8626v100
fh8833v100 fy01 fy01-nand"

SOCS="$@"
[ -z "${SOCS}" ] && SOCS="${ALL_SOCS}"

rc=0
for soc in ${SOCS}; do
    build_soc "${soc}" || { echo "build failed for ${soc}" >&2; rc=1; }
done

exit ${rc}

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
# nsboot runs from SRAM before DDR is up: any ARM compiler that builds
# freestanding code will do
NSBOOT_CROSS_COMPILE=${NSBOOT_CROSS_COMPILE:-${CROSS_COMPILE}}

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

# Grain Media: nsboot, from the SDK's sources in board/grainmedia/nsboot,
# is the first stage the boot ROM loads. One build serves every GM813x: it
# picks the package's DDR table at run time. The GM8139 platform (GM8138S)
# has its own build of it, and "GM8129" in the system header.
NSBOOT=${BOOT_SRCDIR}/output/build-nsboot/nsboot.bin
NSBOOT_GM8139=${BOOT_SRCDIR}/output/build-nsboot-gm8139/nsboot.bin

build_nsboot() {
    [ -f "${NSBOOT}" ] && return 0
    rm -rf output/build-nsboot
    cp -r board/grainmedia/nsboot output/build-nsboot && \
    make -C output/build-nsboot CROSS_COMPILE="${NSBOOT_CROSS_COMPILE}" \
        </dev/null >/dev/null || { rm -f "${NSBOOT}"; return 1; }
}

build_nsboot_gm8139() {
    rm -rf output/build-nsboot-gm8139
    cp -r board/grainmedia/nsboot output/build-nsboot-gm8139 && \
    make -C output/build-nsboot-gm8139 CROSS_COMPILE="${NSBOOT_CROSS_COMPILE}" \
        PLATFORM=gm8139 </dev/null >/dev/null || \
        { rm -f "${NSBOOT_GM8139}"; return 1; }
}

# GM8126: our own first stage, its vendor sources are not public.
NSBOOT_GM8126=${BOOT_SRCDIR}/output/build-nsboot-gm8126/nsboot.bin

build_nsboot_gm8126() {
    rm -rf output/build-nsboot-gm8126
    cp -r board/grainmedia/nsboot-gm8126 output/build-nsboot-gm8126 && \
    make -C output/build-nsboot-gm8126 CROSS_COMPILE="${NSBOOT_CROSS_COMPILE}" \
        </dev/null >/dev/null || { rm -f "${NSBOOT_GM8126}"; return 1; }
}

# gm-image.py puts the NOR system header at 0, nsboot at 0x1000 and
# U-Boot at UBOOT_OFFSET, before the environment.
UBOOT_OFFSET=0x8000

build_grainmedia() {
    soc=$1
    builddir=${BOOT_SRCDIR}/output/build-${soc}-nor
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    signature=
    if [ "${soc}" = gm8126 ]; then
        build_nsboot_gm8126 || return 1
        nsboot=${NSBOOT_GM8126}
        image=openipc/gm8126-image.py
    elif [ "${soc}" = gm8138 ]; then
        build_nsboot_gm8139 || return 1
        nsboot=${NSBOOT_GM8139}
        image=openipc/gm-image.py
        signature=GM8129
    else
        build_nsboot || return 1
        nsboot=${NSBOOT}
        image=openipc/gm-image.py
    fi
    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/${soc}_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    env=$(sed -n 's/^CONFIG_ENV_OFFSET=//p' "${builddir}/.config")
    python3 "${image}" "${nsboot}" "${builddir}/u-boot.bin" \
        "${UBOOT_OFFSET}" "${env}" "output/u-boot-${soc}-nor.bin" ${signature}
}

build_soc() {
    soc=$1
    case "${soc}" in
        gm8126|gm8135|gm8136|gm8138)
            build_grainmedia "${soc}" ;;
        *)
            echo "unsupported SoC: ${soc}" >&2
            return 1 ;;
    esac
}

ALL_SOCS="gm8136 gm8135 gm8138 gm8126"

SOCS="$@"
[ -z "${SOCS}" ] && SOCS="${ALL_SOCS}"

rm -f "${NSBOOT}"
rc=0
for soc in ${SOCS}; do
    build_soc "${soc}" || { echo "build failed for ${soc}" >&2; rc=1; }
done

exit ${rc}

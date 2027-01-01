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
    rm -f common/openipc.c include/openipc.h include/openipc-spinor*.h \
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

# Anyka AK39: the boot ROM runs the PLL and DDR set-up in the image's header,
# then copies U-Boot to its link address and starts it there (EV330: loads the
# first stage from openipc/ak39-spl, which does that).
build_ak39() {
    soc=$1
    family=$2
    data=$3
    builddir=${BOOT_SRCDIR}/output/build-${soc}-nor
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/${soc}_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    stage=
    if [ "${family}" = ev330 ]; then
        stage=${builddir}/ak39-spl/stage.bin
        make -C openipc/ak39-spl O="${builddir}/ak39-spl" || return 1
    fi

    text=$(sed -n 's/^CONFIG_SYS_TEXT_BASE=//p' "${builddir}/.config")
    python3 openipc/ak39-image.py ${family} ${data} ${stage} \
        "${builddir}/u-boot.bin" "${text}" "output/u-boot-${soc}-nor.bin"
}

build_soc() {
    soc=$1
    case "${soc}" in
        ak3918ev200)
            build_ak39 "${soc}" ev200 openipc/ak3918ev200.rvs ;;
        ak3916ev300|ak3918ev300|ak3919ev300)
            build_ak39 "${soc}" ev300 openipc/ak39ev300.rvs ;;
        ak3918ev300l)
            build_ak39 "${soc}" ev300l openipc/ak3918ev300l.rvs ;;
        ak3918av100|ak3918av100x)
            build_ak39 "${soc}" av100 openipc/${soc}.rvs ;;
        ak3918av130)
            build_ak39 "${soc}" av130 openipc/ak3918av130.rvs ;;
        ak3918ev330|ak3919ev330|ak3918ev331)
            build_ak39 "${soc}" ev330 openipc/ak39ev330.rvs ;;
        *)
            echo "unsupported SoC: ${soc}" >&2
            return 1 ;;
    esac
}

ALL_SOCS="ak3918ev200 ak3916ev300 ak3918ev300 ak3919ev300 ak3918ev300l ak3918av100 ak3918av100x ak3918av130 ak3918ev330 ak3919ev330 ak3918ev331"

SOCS="$@"
[ -z "${SOCS}" ] && SOCS="${ALL_SOCS}"

rc=0
for soc in ${SOCS}; do
    build_soc "${soc}" || { echo "build failed for ${soc}" >&2; rc=1; }
done

exit ${rc}

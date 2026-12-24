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

# Xiongmai: U-Boot runs in place from flash, so the image is u-boot.bin as
# linked, with no compressed loader in front of it (the XM232's: behind a
# fixed 32-byte header).
build_xm() {
    soc=$1
    kind=$2
    builddir=${BOOT_SRCDIR}/output/build-${soc}-${kind}
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"
    fragments="openipc/openipc_config openipc/${soc}_config"

    rm -rf "${builddir}"
    mkconfig "${builddir}" ${fragments} && \
    { [ "${kind}" != ram ] || cat openipc/xm_ram_config >> "${builddir}/.config"; } && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    out="output/u-boot-${soc}-${kind}.bin"
    case "${soc}" in
        xm232)
            # The XM232's flash starts with the 32-byte header its vendor
            # images carry; U-Boot is linked behind it, at 0x60000020.
            { printf '\322\243\130\207\077\066\056\353'
              head -c 24 /dev/zero
              cat "${builddir}/u-boot.bin"; } > "${out}" ;;
        *)
            cp "${builddir}/u-boot.bin" "${out}" ;;
    esac || return 1
    # The RAM build is started by the board's own U-Boot with bootm, which
    # takes a legacy uImage: a "kernel" loaded at the link address.
    if [ "${kind}" = ram ]; then
        base=$(sed -n 's/^CONFIG_SYS_TEXT_BASE=//p' "${builddir}/.config")
        "${builddir}/tools/mkimage" -A arm -O linux -T kernel -C none \
            -a "${base}" -e "${base}" -n "OpenIPC U-Boot ${soc} RAM" \
            -d "${builddir}/u-boot.bin" "output/u-boot-${soc}-ram.img" >/dev/null
    fi
}

build_soc() {
    soc=$1
    case "${soc}" in
        xm510|xm530|xm550|xm530v200|xm533|xm535d1|xm535d2|xm535w1|xm232|xm8520d|xm8536d|xm8521dv200|xm8536e)
            build_xm "${soc}" nor ;;
        # Started from DDR by the board's own U-Boot (openipc/xm_ram_config)
        xm530v200-ram)
            build_xm "${soc%-ram}" ram ;;
        *)
            echo "unsupported SoC: ${soc}" >&2
            return 1 ;;
    esac
}

ALL_SOCS="xm510 xm530 xm550 xm530v200 xm533 xm535d1 xm535d2 xm535w1 xm232 xm8520d xm8536d xm8521dv200 xm8536e"

SOCS="$@"
[ -z "${SOCS}" ] && SOCS="${ALL_SOCS}"

rc=0
for soc in ${SOCS}; do
    build_soc "${soc}" || { echo "build failed for ${soc}" >&2; rc=1; }
done

exit ${rc}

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

# SPL=open: beside each image the same one with openipc/sigmastar-spl in place
# of the vendor's IPL and IPL_CUST, output/u-boot-<soc>-<nor|nand>-openspl.bin.
# Ifado's images have no other. OPEN_ONLY's have that one image only, by the
# usual name, with or without it.
OPEN_ONLY="ssc385 ssc385d ssc387"
OPEN_SPL=${SPL}
unset SPL
case "${OPEN_SPL}" in
    ''|open) ;;
    *) echo "SPL=${OPEN_SPL}: only SPL=open is known" >&2; exit 1 ;;
esac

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

# SigmaStar infinity3: the vendor's IPL trains the DDR and loads IPL_CUST,
# which unpacks U-Boot from the MXP partition UBOOT to its link address.
# The boot partition holds all of it (openipc/infinity3-image.py).
build_infinity3() {
    soc=$1
    ipl=$2
    builddir=${BOOT_SRCDIR}/output/build-${soc}-nor
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/${soc}_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    python3 openipc/infinity3-image.py ${ipl} openipc/infinity3-ipl-cust.bin \
        "${builddir}/u-boot.bin" "${soc}" "output/u-boot-${soc}-nor.bin"
}

# SigmaStar infinity2m and infinity6*: the same IPL and IPL_CUST, the layout
# of OpenIPC's vendor U-Boot (openipc/sigmastar-image.py). All parts of a die
# share its stages; only U-Boot's Kconfig target differs. A part whose package
# or DRAM the die's IPL does not know brings its own, openipc/<die>-<soc>-ipl.bin
# and, where the pair comes together, -ipl-cust.bin.
build_die() {
    soc=$1
    die=$2
    tag=$3
    table=$4
    builddir=${BOOT_SRCDIR}/output/build-${soc}-nor
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/${die}_config \
        openipc/${soc}_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    ipl=openipc/${die}-ipl.bin
    cust=openipc/${die}-ipl-cust.bin
    [ -f openipc/${die}-${soc}-ipl.bin ] && ipl=openipc/${die}-${soc}-ipl.bin
    [ -f openipc/${die}-${soc}-ipl-cust.bin ] && \
        cust=openipc/${die}-${soc}-ipl-cust.bin

    python3 openipc/sigmastar-image.py --ipl ${ipl} \
        --ipl-cust ${cust} ${table} --tag "${tag}" \
        --uboot "${builddir}/u-boot.bin" --soc "${soc}" \
        --out "output/u-boot-${soc}-nor.bin"
}

# The same on SPI NAND: its own 2 MiB layout, SNI and PNI, the environment and
# firmware of OpenIPC's NAND images (openipc/nand_config).
build_nand() {
    soc=$1
    die=$2
    tag=$3
    builddir=${BOOT_SRCDIR}/output/build-${soc}-nand
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/${die}_config \
        openipc/${soc}_config openipc/nand_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    ipl=openipc/${die}-ipl.bin
    cust=openipc/${die}-ipl-cust.bin
    [ -f openipc/${die}-nand-ipl.bin ] && ipl=openipc/${die}-nand-ipl.bin
    [ -f openipc/${die}-nand-ipl-cust.bin ] && \
        cust=openipc/${die}-nand-ipl-cust.bin
    # The SSC339G's stages read either flash; the SSR621Q's are from a NOR
    # camera and its NAND image keeps the die's
    if [ "${soc}" = ssc339g ]; then
        ipl=openipc/${die}-${soc}-ipl.bin
        cust=openipc/${die}-${soc}-ipl-cust.bin
    fi

    python3 openipc/sigmastar-image.py --nand --ipl ${ipl} --ipl-cust ${cust} \
        --gcis openipc/${die}-nand-sni.bin --pni openipc/${die}-nand-pni.bin \
        ${4} --tag "${tag}" --uboot "${builddir}/u-boot.bin" --soc "${soc}" \
        --out "output/u-boot-${soc}-nand.bin"
}

# SigmaStar Iford: the SDK's NOR boot.bin, U-Boot in place of its own
build_iford() {
    soc=$1
    builddir=${BOOT_SRCDIR}/output/build-${soc}-nor
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/iford_config \
        openipc/${soc}_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    python3 openipc/sigmastar-image.py --ipl openipc/iford-${soc}-ipl.bin \
        --ipl-cust openipc/iford-${soc}-ipl-cust.bin \
        --iford-cis openipc/iford-cis.bin --tag IFRD \
        --uboot "${builddir}/u-boot.bin" --soc "${soc}" \
        --out "output/u-boot-${soc}-nor.bin"
}

# SigmaStar Ifado: openipc/sigmastar-spl is the first stage. It tries a card,
# then the serial line, when the flash has no U-Boot
build_ifado() {
    soc=$1
    builddir=${BOOT_SRCDIR}/output/build-${soc}-nor
    spldir=${BOOT_SRCDIR}/output/build-${soc}-nor-spl
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    rm -rf "${builddir}" "${spldir}" "output/u-boot-${soc}-nor-openspl.bin"
    mkconfig "${builddir}" openipc/openipc_config openipc/ifado_config \
        openipc/${soc}_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null && \
    make -C openipc/sigmastar-spl SOC="${soc}" CONFIG=SD=1 OUT="${spldir}" && \
    python3 openipc/sigmastar-flash-table.py openipc/ifado-nor-flash.txt \
        "${spldir}/flash.bin" || return 1

    python3 openipc/sigmastar-image.py --ipl "${spldir}/ipl.bin" \
        --ifado-flash "${spldir}/flash.bin" --tag IFDO \
        --uboot "${builddir}/u-boot.bin" --soc "${soc}" \
        --out "output/u-boot-${soc}-nor.bin"
}

# The IPL by package, TF-A's address by the DDR's size
ifliegen_part() {
    case "$1" in
        ssc034a) part=ssc034a tfa_load=0x27FE0000 ;;
        ssc385d) part=ssc034b tfa_load=0x27FE0000 ;;
        *) part=ssc034b tfa_load=0x23FE0000 ;;
    esac
}

build_ifado_nand() {
    soc=$1
    builddir=${BOOT_SRCDIR}/output/build-${soc}-nand
    spldir=${BOOT_SRCDIR}/output/build-${soc}-nand-spl
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    rm -rf "${builddir}" "${spldir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/ifado_config \
        openipc/${soc}_config openipc/nand_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null && \
    make -C openipc/sigmastar-spl SOC="${soc}" CONFIG="NAND=1 SD=1" \
        OUT="${spldir}" && \
    python3 openipc/sigmastar-flash-table.py openipc/ifado-nand-flash.txt \
        "${spldir}/flash.bin" || return 1

    python3 openipc/sigmastar-image.py --ipl "${spldir}/ipl.bin" \
        --ifado-nand-flash "${spldir}/flash.bin" --tag IFDO \
        --uboot "${builddir}/u-boot.bin" --soc "${soc}" \
        --out "output/u-boot-${soc}-nand.bin"
}

# SigmaStar Ifliegen: IPL, TF-A's SP_MIN, IPL_CUST, then U-Boot
build_ifliegen() {
    soc=$1
    ifliegen_part "${soc}"
    builddir=${BOOT_SRCDIR}/output/build-${soc}-nor
    image=output/u-boot-${soc}-nor.bin
    open_only "${soc}" && image=${builddir}/vendor-spl.bin
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/ifliegen_config \
        openipc/${soc}_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    python3 openipc/sigmastar-image.py --ipl openipc/ifliegen-${part}-ipl.bin \
        --ipl-cust openipc/ifliegen-${part}-ipl-cust.bin \
        --ifliegen-tfa openipc/ifliegen-tf-a.bin \
        --ifliegen-tfa-load ${tfa_load} \
        --ifliegen-nri openipc/ifliegen-flash.nri \
        --ifliegen-list openipc/ifliegen-flash-list.nri --tag IFLG \
        --uboot "${builddir}/u-boot.bin" --soc "${soc}" \
        --out "${image}"
}

# Ifliegen on SPI NAND: the CIS and both boot copies built from the SDK's
build_ifliegen_nand() {
    soc=$1
    ifliegen_part "${soc}"
    builddir=${BOOT_SRCDIR}/output/build-${soc}-nand
    image=output/u-boot-${soc}-nand.bin
    open_only "${soc}" && image=${builddir}/vendor-spl.bin
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/ifliegen_config \
        openipc/${soc}_config openipc/nand_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    python3 openipc/sigmastar-image.py --ipl openipc/ifliegen-nand-ipl.bin \
        --ipl-cust openipc/ifliegen-nand-ipl-cust.bin \
        --ifliegen-tfa openipc/ifliegen-tf-a.bin \
        --ifliegen-tfa-load ${tfa_load} \
        --ifliegen-sni openipc/ifliegen-nand-sni.bin \
        --ifliegen-sni-list openipc/ifliegen-nand-sni-list.bin \
        --sni-part 57 --tag IFLG \
        --uboot "${builddir}/u-boot.bin" --soc "${soc}" \
        --out "${image}"
}

build_iford_nand() {
    soc=$1
    builddir=${BOOT_SRCDIR}/output/build-${soc}-nand
    make_opts="-C ${BOOT_SRCDIR} O=${builddir} -j$(nproc)"

    rm -rf "${builddir}"
    mkconfig "${builddir}" openipc/openipc_config openipc/iford_config \
        openipc/${soc}_config openipc/nand_config && \
    make ${make_opts} olddefconfig </dev/null >/dev/null && \
    make ${make_opts} </dev/null || return 1

    python3 openipc/sigmastar-image.py \
        --iford-nand-cis openipc/iford-${soc}-nand-cis.bin \
        --iford-nand-boot openipc/iford-${soc}-nand-boot.bin --tag IFRD \
        --uboot "${builddir}/u-boot.bin" --soc "${soc}" \
        --out "output/u-boot-${soc}-nand.bin"
}

open_only() {
    case " ${OPEN_ONLY} " in
        *" ${1%-nand} "*) return 0 ;;
    esac
    return 1
}

build_soc() {
    soc=$1
    mxp="--mxp openipc/sigmastar-mxp.bin"
    case "${soc}" in
        msc313e)
            build_infinity3 "${soc}" openipc/infinity3-msc313e-ipl.bin ;;
        msc316dc|msc316dm)
            build_infinity3 "${soc}" openipc/infinity3-msc316-ipl.bin ;;
        ssd201|ssd202d|ssr621q)
            build_die "${soc}" infinity2m I2M "${mxp}" ;;
        ssc325|ssc325de|ssc327de)
            build_die "${soc}" infinity6 I6 "${mxp}" ;;
        ssc333|ssc335|ssc335de|ssc337|ssc337de)
            build_die "${soc}" infinity6b0 I6B0 "${mxp}" ;;
        ssc30kd|ssc30kq|ssc338q|ssc339g)
            build_die "${soc}" infinity6e I6E "${mxp}" ;;
        ssc377|ssc377d|ssc377de|ssc377qe|ssc378de|ssc378qe)
            build_die "${soc}" infinity6c I6C \
                "--gcis openipc/infinity6c-gcis.bin" ;;
        ssc359g)
            build_die "${soc}" mercury6 M6 "${mxp}" ;;
        ssc029a|ssc029b|ssc029c)
            build_iford "${soc}" ;;
        ssc375|ssc373)
            build_ifado "${soc}" ;;
        ssc034a|ssc034b|ssc385|ssc385d|ssc387)
            build_ifliegen "${soc}" ;;
        ssc029a-nand)
            build_iford_nand ssc029a ;;
        ssc375-nand|ssc373-nand)
            build_ifado_nand "${soc%-nand}" ;;
        ssc034a-nand|ssc034b-nand|ssc385-nand|ssc385d-nand|ssc387-nand)
            build_ifliegen_nand "${soc%-nand}" ;;
        ssd201-nand|ssd202d-nand|ssr621q-nand)
            build_nand "${soc%-nand}" infinity2m I2M \
                "--nand-i2m --sni-part 2 --sni-list openipc/infinity2m-nand-sni-list.bin" ;;
        ssc377-nand|ssc377d-nand|ssc377de-nand|ssc377qe-nand|ssc378de-nand|ssc378qe-nand)
            build_nand "${soc%-nand}" infinity6c I6C \
                "--nand-6c --sni-list openipc/infinity6c-nand-sni-list.bin" ;;
        ssc325-nand|ssc325de-nand|ssc327de-nand)
            build_nand "${soc%-nand}" infinity6 I6 ;;
        ssc333-nand|ssc335-nand|ssc335de-nand|ssc337-nand|ssc337de-nand)
            build_nand "${soc%-nand}" infinity6b0 I6B0 ;;
        ssc30kd-nand|ssc30kq-nand|ssc338q-nand|ssc339g-nand)
            build_nand "${soc%-nand}" infinity6e I6E ;;
        *)
            echo "unsupported SoC: ${soc}" >&2
            return 1 ;;
    esac
}

build_open_spl() {
    [ "${OPEN_SPL}" = open ] || open_only "$1" || return 0
    case "$1" in
        ssc375|ssc373|ssc375-nand|ssc373-nand) return 0 ;;
        *-nand) image=u-boot-$1 config=NAND=1 ;;
        *) image=u-boot-$1-nor config= ;;
    esac
    stock=output/${image}.bin
    open=output/${image}-openspl.bin
    if open_only "$1"; then
        stock=output/build-${image#u-boot-}/vendor-spl.bin
        open=output/${image}.bin
    fi
    case "$1" in
        ssc333*|ssc335*|ssc337*) config="${config} SD=1" ;;
    esac
    make -C openipc/sigmastar-spl SOC="${1%-nand}" CONFIG="${config}" \
        OUT="${BOOT_SRCDIR}/output/build-$1-openspl" \
        STOCK="${BOOT_SRCDIR}/${stock}" \
        IMAGE="${BOOT_SRCDIR}/${open}" replace
}

NOR_SOCS="msc313e msc316dc msc316dm ssd201 ssd202d ssr621q ssc325 ssc325de
    ssc327de ssc333 ssc335 ssc335de ssc337 ssc337de ssc30kd ssc30kq ssc338q
    ssc339g ssc377 ssc377d ssc377de ssc377qe ssc378de ssc378qe ssc029a ssc029b
    ssc029c ssc375 ssc373 ssc034a ssc034b ssc385 ssc385d ssc387 ssc359g"
NAND_SOCS="ssd201 ssd202d ssr621q ssc325 ssc325de ssc327de ssc333 ssc335
    ssc335de ssc337 ssc337de ssc30kd ssc30kq ssc338q ssc339g ssc377 ssc377d
    ssc377de ssc377qe ssc378de ssc378qe"
ALL_SOCS="${NOR_SOCS} $(for s in ${NAND_SOCS}; do echo "${s}-nand"; done)
    ssc029a-nand ssc375-nand ssc373-nand ssc034a-nand ssc034b-nand
    ssc385-nand ssc385d-nand ssc387-nand"

SOCS="$@"
[ -z "${SOCS}" ] && SOCS="${ALL_SOCS}"

rc=0
for target in ${SOCS}; do
    build_soc "${target}" && build_open_spl "${target}" ||
        { echo "build failed for ${target}" >&2; rc=1; }
done

exit ${rc}

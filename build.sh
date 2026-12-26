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

export BOOT_SRCDIR=$(pwd)

mkdir -p output

build_gzip() {
    if [ -x tools/utils/bin/gzip ] && [ -z "$GZIP_REBUILD" ]; then
        return 0
    fi
    echo "Building gzip from source (extras/gzip-1.11, WSIZE=0x2000)"
    # Keep autotools from regenerating Makefile.in/configure on a fresh checkout
    touch "${BOOT_SRCDIR}/extras/gzip-1.11/aclocal.m4" \
          "${BOOT_SRCDIR}/extras/gzip-1.11/configure" \
          "${BOOT_SRCDIR}/extras/gzip-1.11/Makefile.in" \
          "${BOOT_SRCDIR}/extras/gzip-1.11/lib/Makefile.in" \
          "${BOOT_SRCDIR}/extras/gzip-1.11/lib/config.hin" \
          "${BOOT_SRCDIR}/extras/gzip-1.11/doc/Makefile.in" \
          "${BOOT_SRCDIR}/extras/gzip-1.11/tests/Makefile.in" \
          "${BOOT_SRCDIR}/extras/gzip-1.11/doc/stamp-vti" \
          "${BOOT_SRCDIR}/extras/gzip-1.11/doc/version.texi" \
          "${BOOT_SRCDIR}/extras/gzip-1.11/doc/gzip.info" \
          "${BOOT_SRCDIR}/extras/gzip-1.11/gzip.1" \
          "${BOOT_SRCDIR}/extras/gzip-1.11/gunzip.1" \
          "${BOOT_SRCDIR}/extras/gzip-1.11/gzexe.1"
    rm -rf output/gzip-build
    mkdir -p output/gzip-build tools/utils/bin
    ( cd output/gzip-build && \
      "${BOOT_SRCDIR}/extras/gzip-1.11/configure" \
          CFLAGS="-O2 -DWSIZE=0x2000" >/dev/null && \
      make -j"$(nproc)" >/dev/null ) || return 1
    cp output/gzip-build/gzip tools/utils/bin/gzip || return 1
    strip tools/utils/bin/gzip 2>/dev/null || true
}

build_gzip || { echo "gzip build failed" >&2; exit 1; }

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
        include/openipc-spinor.h include/configs/openipc-common.h \
        openipc/common.config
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

mkflags(){
    BOOT_BUILDDIR=${BOOT_SRCDIR}/output/build-${soc}
    MAKE_OPTS="-C ${BOOT_SRCDIR} O=${BOOT_BUILDDIR} -j`nproc`"
}

make distclean </dev/null >/dev/null 2>&1

# V500 family (hi3516cv500 / dv300 / av300): NOR + NAND, mini-boot
build_v500() {
    soc=$1
    mkflags

    rm -rf ${BOOT_BUILDDIR}
    mkdir -p ${BOOT_BUILDDIR}/drivers/ddr/
    cp -arf ${BOOT_SRCDIR}/drivers/ddr/hisilicon ${BOOT_BUILDDIR}/drivers/ddr/
    cp openipc/${soc}_reginfo.bin ${BOOT_BUILDDIR}/.reg
    # NOR
    cat ${BOOT_SRCDIR}/openipc/openipc_config > ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/${soc}_config >> ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/common.config >> ${BOOT_BUILDDIR}/.config && \
    echo "CONFIG_PRODUCT_SOC=\"${soc}\"" >> ${BOOT_BUILDDIR}/.config && \
    echo "CONFIG_PRODUCT_SOCMODEL=\"${model}\"" >> ${BOOT_BUILDDIR}/.config && \
    make ${MAKE_OPTS} olddefconfig </dev/null >/dev/null && \
    make ${MAKE_OPTS} KCFLAGS="-DVENDOR_HISILICON" </dev/null && \
    make ${MAKE_OPTS} u-boot-z.bin </dev/null && \
    cp ${BOOT_BUILDDIR}/u-boot-${soc}.bin ${BOOT_BUILDDIR}/../u-boot-${soc}-nor.bin || return 1
    # NAND
    cat ${BOOT_SRCDIR}/openipc/openipc_config > ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/${soc}_config >> ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/nand_config >> ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/common.config >> ${BOOT_BUILDDIR}/.config && \
    echo "CONFIG_PRODUCT_SOC=\"${soc}\"" >> ${BOOT_BUILDDIR}/.config && \
    make ${MAKE_OPTS} olddefconfig </dev/null >/dev/null && \
    make ${MAKE_OPTS} KCFLAGS="-DVENDOR_HISILICON" </dev/null && \
    make ${MAKE_OPTS} u-boot-z.bin </dev/null && \
    cp ${BOOT_BUILDDIR}/u-boot-${soc}.bin ${BOOT_BUILDDIR}/../u-boot-${soc}-nand.bin || return 1
}

# Signed boot images: the boot ROM of these SoCs starts a GSL first stage,
# which trains DDR from a register table and loads U-Boot. image_tool packs
# the three into u-boot-<soc>[-<model>]-<flash>.bin, one per DDR binning; U-Boot
# itself is the same for all of a SoC's binnings and is built once per flash
# type. Every SoC gets a NOR image; those in BOOTIMG_NAND_SOCS also get a NAND
# one, whose U-Boot adds openipc/nand_config (nand/ubi commands, env in NAND,
# the UBI layout of openipc-common.h).
#
#   soc  model  reginfo/<table>  arch  packer  gsl
#
# arch picks the cross compiler (arm: CROSS_COMPILE, arm64: CROSS_COMPILE64);
# packer is the image_tool directory of the SoC's SDK generation; gsl is the
# GSL source the packer's input/gsl.bin is built from, a prebuilt GSL to pack
# instead of it, or "-" to use the prebuilt one it ships. A model of "-" names
# the image after the SoC alone.
#
# hi3516cv610 20s/20g build the GSL from source (gsl/). The earlier factory
# blob (image_tool/input/gsl-20250416.bin, dumped from a production K662C6S)
# handed off to Linux with the tsensor/HPM clocks left gated, which stalls the
# SoC power/thermal bring-up on the 20s module and hangs boot after the kernel
# loads its vendor modules. The in-tree gsl's start_svb() enables those clocks
# (TSENSOR_CTRL_CLK_REG 0x11014740, HPM at 0x11014984/0x11014988) and leaves
# them on, and trains the 128M DDR3 -- HW-verified on a K662C6S (Hi3516CV613).
# The DDR-training hang the factory blob was meant to avoid (u-boot#69) does
# not reproduce with a from-source build.
#
# hi3516cv610 00s-128m is an 00S (OTP 0x240107) on 128M of external DDR3, not
# the 512M board of the 00s/00g rows: the 00 parts are TFBGA with the DDR on
# the board, so their table is per board. Its table comes from the factory flash
# of an H5SVX-50PSD-V2 (defib#148): the 20s table relabelled as an 00S (svb
# type 3) fails DDR training on it, and this one differs from the 20s table
# in about 70 DDR controller and PHY timings. The factory tables carry no
# header; the reginfo file adds the one the GSL skips, to name the table.
BOOTIMG_TABLE="
hi3516cv610 10b     Hi3516CV610-DMEB_4L_DDR2_1333M_64MB_16bit-A7_950M_QFN.bin        arm   image_tool             -
hi3516cv610 20s     Hi3516CV610-DMEB_4L_DDR3_2133M_128MB_16bit-A7_950M_QFN.bin       arm   image_tool             gsl
hi3516cv610 20g     Hi3516CV610-DMEB_4L_DDR3_2133M_128MB_16bit-A7_950M_QFN.bin       arm   image_tool             gsl
hi3516cv610 00s     Hi3516CV610-DMEB_4L_DDR3_2133M_512MB_16bit-A7_950M_BGA.bin       arm   image_tool             -
hi3516cv610 00g     Hi3516CV610-DMEB_4L_DDR3_2133M_512MB_16bit-A7_950M_BGA.bin       arm   image_tool             -
hi3516cv610 00s-128m Hi3516CV610-H5SVX-50PSD-V2_00S_DDR3_128MB_16bit-A7_BGA.bin   arm   image_tool             gsl
hi3516cv608 -       Hi3516CV608-DMEB_4L_DDR2_1333M_64MB_16bit-A7_950M_QFN.bin        arm   image_tool             -
hi3519dv500 dmeb    Hi3519DV500-DMEB_6L_T_DDR4_2666M-2GB_16bitx2-A55_1G.bin          arm64 image_tool_hi3519dv500 gsl_hi3519dv500
hi3519dv500 dmebpro Hi3519DV500-DMEBPRO_4L_flyby_DDR4_2666M-2GB_16bitx2-A55_1G.bin   arm64 image_tool_hi3519dv500 gsl_hi3519dv500
"

# hi3519dv500: SPI NAND boards (e.g. W25N04KV on the Taobao DMEBPRO kit).
BOOTIMG_NAND_SOCS="hi3519dv500"

# The FMC boot space is 1 MiB (Hi3519DV500 data sheet 5.3.4). OpenIPC's
# boot partition ends earlier, at the environment in openipc-hisilicon.h.
finish_dv500_image() {
    size=$(wc -c < "$1") || return 1
    limit=$((0xc0000))
    [ "$2" != nor ] || limit=$((0x80000))
    if [ "$size" -gt "$limit" ]; then
        echo "$1 is $size bytes, exceeds the $limit-byte boot partition" >&2
        rm -f "$1"
        return 1
    fi
    if [ "$2" != nor ]; then
        # FMC V100 checks the empty-block mark on the last page (flash
        # porting guide 2.6). Zero-pad outside the GSL payload so that
        # nand write.trimffs programs that page too.
        truncate -s %128K "$1" || return 1
    fi
}

bootimg_rows() {
    echo "${BOOTIMG_TABLE}" | awk -v soc="$1" -v model="$2" '$1 == soc && (!model || $2 == model)'
}

# A board build selects one DDR table ($3) and adds a config fragment ($4).
build_bootimg() {
    soc=$1
    flash=${2:-nor}
    board=$4
    rows=$(bootimg_rows "$soc" "$3")
    [ -n "$rows" ] || return 1
    arch=$(echo "${rows}" | awk 'NR == 1 {print $4}')
    cc=${CROSS_COMPILE}
    [ "${arch}" = arm64 ] && cc=${CROSS_COMPILE64:-aarch64-linux-gnu-}
    mkflags

    # The DDR training command binary builds in the source tree: the
    # ddr_training_clean drops what the SoC before left there, which may be
    # the other architecture's.
    rm -rf ${BOOT_BUILDDIR}
    mkdir -p ${BOOT_BUILDDIR}
    cat ${BOOT_SRCDIR}/openipc/openipc_config > ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/${soc}_config >> ${BOOT_BUILDDIR}/.config && \
    { [ "${flash}" = nor ] || cat ${BOOT_SRCDIR}/openipc/nand_config >> ${BOOT_BUILDDIR}/.config; } && \
    cat ${BOOT_SRCDIR}/openipc/common.config >> ${BOOT_BUILDDIR}/.config && \
    { [ -z "$board" ] || cat "openipc/${soc}_${board}.config" >> ${BOOT_BUILDDIR}/.config; } && \
    echo "CONFIG_PRODUCT_SOC=\"${soc}\"" >> ${BOOT_BUILDDIR}/.config && \
    make ${MAKE_OPTS} CROSS_COMPILE=${cc} olddefconfig </dev/null >/dev/null && \
    make ${MAKE_OPTS} CROSS_COMPILE=${cc} ddr_training_clean </dev/null >/dev/null && \
    make ${MAKE_OPTS} CROSS_COMPILE=${cc} KCFLAGS="-DVENDOR_HISILICON" </dev/null && \
    make ${MAKE_OPTS} CROSS_COMPILE=${cc} u-boot-z.bin </dev/null && \
    make ${MAKE_OPTS} CROSS_COMPILE=${cc} u-boot-z.clean </dev/null || return 1
    # The QEMU smoke test boots the NOR build.
    if [ "${flash}" = nor ]; then
        cp ${BOOT_BUILDDIR}/u-boot-${soc}.bin output/smoke-${soc}.bin || return 1
    fi

    # The packer reads one fixed input/gsl.bin. A row that names a prebuilt
    # GSL swaps it in for its own image only, so the tracked default is put
    # back before every other row and once the table is done.
    # A packer whose GSL is built from source ships no default.
    packer=$(echo "${rows}" | awk 'NR == 1 {print $5}')
    dflt=${BOOT_BUILDDIR}/gsl-default.bin
    rm -f ${dflt}
    [ -f ${packer}/input/gsl.bin ] && { cp ${packer}/input/gsl.bin ${dflt} || return 1; }
    # An interrupted build can still leave a row's prebuilt there; saving it
    # as the default would pack it into every "-" row.
    for f in $(echo "${rows}" | awk '{print $6}'); do
        if [ -f "${f}" ] && [ -f ${dflt} ] && cmp -s ${f} ${dflt}; then
            echo "${packer}/input/gsl.bin holds ${f}, not the default:" \
                "restore it with git checkout -- ${packer}/input/gsl.bin" >&2
            return 1
        fi
    done
    echo "${rows}" | while read -r _ model reginfo _ packer gsl; do
        if [ "${gsl}" = - ]; then
            cp ${dflt} ${packer}/input/gsl.bin || return 1
        elif [ -f "${gsl}" ]; then
            cp ${gsl} ${packer}/input/gsl.bin || return 1
        else
            # Its Makefile takes include paths from $(PWD): build from inside.
            (cd ${gsl} && make CROSS_COMPILE=${cc} CHIP=${soc} </dev/null >/dev/null) && \
            cp ${gsl}/pub/gsl.bin ${packer}/input/gsl.bin || return 1
        fi
        out=u-boot-${soc}-${model}-${flash}.bin
        [ "${model}" = - ] && out=u-boot-${soc}-${flash}.bin
        [ -n "$board" ] && out=u-boot-${soc}-$(echo "$board" | tr _ -).bin
        # The packer reports failures but still exits 0: check its output.
        rm -f ${packer}/image/oem/boot_image.bin
        cp ${BOOT_BUILDDIR}/u-boot-${soc}.bin ${packer}/input/u-boot-original.bin && \
        cp reginfo/${reginfo} ${packer}/input/reg_info.bin && \
        (cd ${packer}/oem && python3 oem_quick_build.py >/dev/null) && \
        test -f ${packer}/image/oem/boot_image.bin && \
        mv ${packer}/image/oem/boot_image.bin output/${out} || return 1
        if [ "${soc}" = hi3519dv500 ]; then
            finish_dv500_image "output/$out" "$flash" || return 1
        fi
    done
    st=$?
    # Put the default back whether or not every row packed: a row that fails
    # after its prebuilt was swapped in would otherwise leave it in place,
    # and the next build would save it as the default and pack it into the
    # "-" rows, cv608 included.
    [ -f ${dflt} ] && { cp ${dflt} ${packer}/input/gsl.bin || return 1; }
    return ${st}
}

# ARM926EJS families (hi3516cv200 / hi3518ev200, hi3516cv300 / hi3516ev100):
# NOR, plus NAND when the third argument is "nand"; a fourth takes the DDR
# table of that name, a fifth names the images
build_nor_ddr() {
    soc=$1
    out=$2
    flash=$3
    reg=${4:-${soc}}
    name=${5:-${soc}}
    mkflags

    rm -rf ${BOOT_BUILDDIR}
    mkdir -p ${BOOT_BUILDDIR}/drivers/ddr/
    cp -arf ${BOOT_SRCDIR}/drivers/ddr/hisilicon ${BOOT_BUILDDIR}/drivers/ddr/
    cp openipc/${reg}_reginfo.bin ${BOOT_BUILDDIR}/.reg
    cat ${BOOT_SRCDIR}/openipc/openipc_config > ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/${soc}_config >> ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/common.config >> ${BOOT_BUILDDIR}/.config && \
    echo "CONFIG_PRODUCT_SOC=\"${soc}\"" >> ${BOOT_BUILDDIR}/.config && \
    make ${MAKE_OPTS} olddefconfig </dev/null >/dev/null && \
    make ${MAKE_OPTS} KCFLAGS="-DVENDOR_HISILICON" BOOT_SRCDIR=${BOOT_SRCDIR} </dev/null && \
    make ${MAKE_OPTS} u-boot-z.bin </dev/null && \
    cp ${BOOT_BUILDDIR}/${out} ${BOOT_BUILDDIR}/../u-boot-${name}-nor.bin || return 1
    [ "${flash}" = nand ] || return 0
    # NAND
    cat ${BOOT_SRCDIR}/openipc/openipc_config > ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/${soc}_config >> ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/nand_config >> ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/common.config >> ${BOOT_BUILDDIR}/.config && \
    echo "CONFIG_PRODUCT_SOC=\"${soc}\"" >> ${BOOT_BUILDDIR}/.config && \
    make ${MAKE_OPTS} olddefconfig </dev/null >/dev/null && \
    make ${MAKE_OPTS} KCFLAGS="-DVENDOR_HISILICON" BOOT_SRCDIR=${BOOT_SRCDIR} </dev/null && \
    make ${MAKE_OPTS} u-boot-z.bin </dev/null && \
    cp ${BOOT_BUILDDIR}/${out} ${BOOT_BUILDDIR}/../u-boot-${name}-nand.bin || return 1
}

# hi3519v101/av200, hi3520, hi3536 (dv100, cv100, v100), hi3521d, hi3521a, hi3531a,
# hi3516a, hi3518ev100: NOR, reg_info splice; plus NAND when the third
# argument is "nand"
build_nor_splice() {
    soc=$1
    out=$2
    flash=$3
    mkflags

    # no image of an earlier run left behind if this one fails
    rm -f ${BOOT_BUILDDIR}/../u-boot-${soc}-nor.bin \
        ${BOOT_BUILDDIR}/../u-boot-${soc}-nand.bin
    rm -rf ${BOOT_BUILDDIR}
    mkdir -p ${BOOT_BUILDDIR}
    cp openipc/${soc}_reginfo.bin ${BOOT_BUILDDIR}/.reg
    cat ${BOOT_SRCDIR}/openipc/openipc_config > ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/${soc}_config >> ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/common.config >> ${BOOT_BUILDDIR}/.config && \
    echo "CONFIG_PRODUCT_SOC=\"${soc}\"" >> ${BOOT_BUILDDIR}/.config && \
    make ${MAKE_OPTS} olddefconfig </dev/null >/dev/null && \
    make ${MAKE_OPTS} KCFLAGS="-DVENDOR_HISILICON" BOOT_SRCDIR=${BOOT_SRCDIR} </dev/null && \
    make ${MAKE_OPTS} u-boot-z.bin </dev/null && \
    cp ${BOOT_BUILDDIR}/${out} ${BOOT_BUILDDIR}/../u-boot-${soc}-nor.bin || return 1
    [ "${flash}" = nand ] || return 0
    # NAND: the same first stage (the FMC boots both); clean it so it packs
    # the new u-boot.bin, with the DDR table put back
    make ${MAKE_OPTS} u-boot-z.clean </dev/null >/dev/null && \
    cp openipc/${soc}_reginfo.bin ${BOOT_BUILDDIR}/.reg && \
    cat ${BOOT_SRCDIR}/openipc/openipc_config > ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/${soc}_config >> ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/nand_config >> ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/common.config >> ${BOOT_BUILDDIR}/.config && \
    echo "CONFIG_PRODUCT_SOC=\"${soc}\"" >> ${BOOT_BUILDDIR}/.config && \
    make ${MAKE_OPTS} olddefconfig </dev/null >/dev/null && \
    make ${MAKE_OPTS} KCFLAGS="-DVENDOR_HISILICON" BOOT_SRCDIR=${BOOT_SRCDIR} </dev/null && \
    make ${MAKE_OPTS} u-boot-z.bin </dev/null && \
    cp ${BOOT_BUILDDIR}/${out} ${BOOT_BUILDDIR}/../u-boot-${soc}-nand.bin || return 1
}

# Goke/XMedia family: NOR + NAND
build_xmedia() {
    soc=$1
    cfg=$2
    kcflags=$3
    with_cmd_bin=$4
    mkflags

    rm -rf ${BOOT_BUILDDIR}
    mkdir -p ${BOOT_BUILDDIR}/drivers/ddr/xmedia/
    if [ "${with_cmd_bin}" = "yes" ]; then
        mkdir -p ${BOOT_BUILDDIR}/drivers/ddr/xmedia/xmedia/default/cmd_bin/
    fi
    cp -arf ${BOOT_SRCDIR}/drivers/ddr/xmedia/* ${BOOT_BUILDDIR}/drivers/ddr/xmedia/
    cp openipc/${soc}_reginfo.bin ${BOOT_BUILDDIR}/.reg
    # NOR
    cat ${BOOT_SRCDIR}/openipc/openipc_config > ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/${cfg} >> ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/common.config >> ${BOOT_BUILDDIR}/.config && \
    echo "CONFIG_PRODUCT_SOC=\"${soc}\"" >> ${BOOT_BUILDDIR}/.config && \
    make ${MAKE_OPTS} olddefconfig </dev/null >/dev/null && \
    make ${MAKE_OPTS} KCFLAGS="${kcflags}" BOOT_SRCDIR=${BOOT_SRCDIR} </dev/null && \
    make ${MAKE_OPTS} u-boot-z.bin </dev/null && \
    cp ${BOOT_BUILDDIR}/u-boot-xm*.bin ${BOOT_BUILDDIR}/../u-boot-${soc}-nor.bin || return 1
    # NAND
    cat ${BOOT_SRCDIR}/openipc/openipc_config > ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/${cfg} >> ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/nand_config >> ${BOOT_BUILDDIR}/.config && \
    cat ${BOOT_SRCDIR}/openipc/common.config >> ${BOOT_BUILDDIR}/.config && \
    echo "CONFIG_PRODUCT_SOC=\"${soc}\"" >> ${BOOT_BUILDDIR}/.config && \
    make ${MAKE_OPTS} olddefconfig </dev/null >/dev/null && \
    make ${MAKE_OPTS} KCFLAGS="${kcflags}" BOOT_SRCDIR=${BOOT_SRCDIR} </dev/null && \
    make ${MAKE_OPTS} u-boot-z.bin </dev/null && \
    cp ${BOOT_BUILDDIR}/u-boot-xm*.bin ${BOOT_BUILDDIR}/../u-boot-${soc}-nand.bin || return 1
}

# Goke GK7206V1 (xmedia xmorca): NOR + NAND. The register table
# is all that differs between the two dies; the other four (V10, V10B, V11,
# V11AT) have none in the SDK.
build_xmorca() {
    soc=$1
    mkflags

    rm -rf ${BOOT_BUILDDIR}
    mkdir -p ${BOOT_BUILDDIR}
    cp openipc/${soc}_reginfo.bin ${BOOT_BUILDDIR}/.reg
    # The first stage's Makefile does not follow the config: clean it after
    # each image, or the NAND image keeps the NOR image's boot header.
    for flash in nor nand; do
        cat ${BOOT_SRCDIR}/openipc/openipc_config > ${BOOT_BUILDDIR}/.config && \
        cat ${BOOT_SRCDIR}/openipc/gk7206v100_config >> ${BOOT_BUILDDIR}/.config && \
        if [ ${flash} = nand ]; then \
            cat ${BOOT_SRCDIR}/openipc/nand_config >> ${BOOT_BUILDDIR}/.config; \
        fi && \
        cat ${BOOT_SRCDIR}/openipc/common.config >> ${BOOT_BUILDDIR}/.config && \
        echo "CONFIG_PRODUCT_SOC=\"${soc}\"" >> ${BOOT_BUILDDIR}/.config && \
        make ${MAKE_OPTS} olddefconfig </dev/null >/dev/null && \
        make ${MAKE_OPTS} BOOT_SRCDIR=${BOOT_SRCDIR} </dev/null && \
        make ${MAKE_OPTS} u-boot-z.bin </dev/null && \
        cp ${BOOT_BUILDDIR}/u-boot-xmorca.bin ${BOOT_BUILDDIR}/../u-boot-${soc}-${flash}.bin && \
        make ${MAKE_OPTS} u-boot-z.clean </dev/null >/dev/null || return 1
        # U-Boot must end before the DDR calibration area the boot header
        # names (CONFIG_DDR_PARAM_OFFSET in include/configs/xmorca.h); on
        # NAND one spare 128 KiB block below it, as nand write skips bad
        # blocks
        limit=$((0x3F000))
        [ ${flash} = nand ] && limit=$((0x80000 - 0x20000))
        size=$(stat -c %s ${BOOT_BUILDDIR}/../u-boot-${soc}-${flash}.bin)
        if [ ${size} -gt ${limit} ]; then
            echo "u-boot-${soc}-${flash}.bin is ${size} bytes, over its" \
                "${limit}-byte limit below the DDR calibration area" >&2
            return 1
        fi
    done
}

build_soc() {
    soc=$1
    if [ -n "$(bootimg_rows ${soc})" ]; then
        build_bootimg ${soc} nor || return 1
        case " ${BOOTIMG_NAND_SOCS} " in
            *" ${soc} "*) build_bootimg ${soc} nand || return 1 ;;
        esac
        return 0
    fi
    case "${soc}" in
        hi3519dv500-sip-k585k5)
            build_bootimg hi3519dv500 nand dmeb sip_k585k5 ;;
        hi3516cv500|hi3516dv300|hi3516av300)
            build_v500 ${soc} ;;
        hi3516cv200)
            build_nor_ddr ${soc} u-boot-hi3518ev200.bin ;;
        hi3518ev200)
            build_nor_ddr ${soc} u-boot-hi3518ev200.bin nand && \
            build_nor_ddr ${soc} u-boot-hi3518ev200.bin nor hi3516cv200 ${soc}-ddr3 ;;
        hi3516cv300)
            build_nor_ddr ${soc} u-boot-hi3516cv300.bin nand ;;
        hi3516ev100)
            build_nor_ddr ${soc} u-boot-hi3516cv300.bin ;;
        hi3516av200)
            build_nor_splice ${soc} u-boot-${soc}.bin nand ;;
        hi3519v101)
            build_nor_splice ${soc} u-boot-${soc}.bin ;;
        hi3515av100|hi3520av100|hi3521v100|hi3520dv100|hi3520dv200)
            build_nor_splice ${soc} u-boot-hi3520d.bin ;;
        hi3535)
            build_nor_splice ${soc} u-boot-hi3535.bin ;;
        hi3536cv100)
            build_nor_splice ${soc} u-boot-hi3536c.bin ;;
        hi3536dv100)
            build_nor_splice ${soc} u-boot-hi3536dv100.bin ;;
        hi3536v100)
            build_nor_splice ${soc} u-boot-hi3536v100.bin ;;
        hi3521dv100|hi3520dv400)
            build_nor_splice ${soc} u-boot-hi3536c.bin nand ;;
        hi3521a|hi3520dv300)
            build_nor_splice ${soc} u-boot-hi3521a.bin nand ;;
        hi3531a)
            build_nor_splice ${soc} u-boot-hi3531a.bin nand ;;
        hi3516av100|hi3516dv100)
            build_nor_splice ${soc} u-boot-hi3516a.bin nand ;;
        hi3518av100|hi3518cv100|hi3518ev100|hi3516cv100)
            build_nor_splice ${soc} u-boot-hi3518ev100.bin ;;
        gk7201v200|gk7201v300|gk7205v200|gk7205v300|gk7202v300|gk7605v100)
            build_xmedia ${soc} ${soc}_config "" no ;;
        hi3516dv200|hi3516ev200|hi3516ev300|hi3518ev300)
            build_xmedia ${soc} ${soc}_config "-DPRODUCT_SOC=${soc} -DVENDOR_HISILICON" yes ;;
        gk7205v500|gk7205v510|gk7205v530)
            build_xmedia ${soc} xm720xxx_config "" no ;;
        gk7206v11a|gk7206v12a)
            build_xmorca ${soc} ;;
        *)
            echo "unsupported SoC: ${soc}" >&2
            return 1 ;;
    esac
}

ALL_SOCS="hi3516cv500 hi3516dv300 hi3516av300 \
          hi3516cv610 hi3516cv608 hi3519dv500 \
          hi3516cv200 hi3518ev200 \
          hi3516cv300 hi3516ev100 \
          hi3516av200 hi3519v101 \
          hi3515av100 hi3520av100 hi3521v100 hi3520dv100 hi3520dv200 \
          hi3535 hi3536cv100 hi3536dv100 hi3536v100 \
          hi3521dv100 hi3520dv400 \
          hi3521a hi3520dv300 hi3531a \
          hi3516av100 hi3516dv100 \
          hi3518av100 hi3518cv100 hi3518ev100 hi3516cv100 \
          gk7201v200 gk7201v300 gk7205v200 gk7205v300 gk7202v300 gk7605v100 \
          hi3516dv200 hi3516ev200 hi3516ev300 hi3518ev300 \
          gk7205v500 gk7205v510 gk7205v530 \
          gk7206v11a gk7206v12a"

SOCS="$@"
[ -z "${SOCS}" ] && SOCS="${ALL_SOCS}"

rc=0
for soc in ${SOCS}; do
    build_soc ${soc} || { echo "build failed for ${soc}" >&2; rc=1; }
done

make distclean </dev/null >/dev/null 2>&1
exit ${rc}

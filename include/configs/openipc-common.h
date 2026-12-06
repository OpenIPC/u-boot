/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Common OpenIPC configuration for the Xiongmai targets.
 *
 * The single place for the default environment, kept in step with
 * include/configs/openipc-common.h on the openipc-hisilicon branch: the
 * update, recovery and boot-limit commands are the same, only the per-SoC
 * parameters below differ. Per-SoC config headers include this last and must
 * not define CONFIG_EXTRA_ENV_SETTINGS, CONFIG_BOOTARGS or
 * CONFIG_BOOTCOMMAND themselves.
 */

#ifndef __OPENIPC_COMMON_H
#define __OPENIPC_COMMON_H

#include <linux/stringify.h>

/* Default network configuration */
#define CONFIG_IPADDR		192.168.1.10
#define CONFIG_SERVERIP		192.168.1.107
#define CONFIG_NETMASK		255.255.255.0
#define CONFIG_GATEWAYIP	192.168.1.1

#define VENDOR			"xiongmai"

/*
 * Kernel lowmem (mem=). The rest of DDR is the vendor MMZ, which
 * load_xiongmai places from the FIRST kernel argument, so mem= has to stay
 * first in every bootargs below.
 *
 * On the V200 series and XM232 the MMZ holds the whole open media pipeline
 * (libxmv200 on openxiongmai's modules): each value below is the largest
 * Linux share with which that pipeline starts the chip's streams and a
 * JPEG snapshot, measured in qemu-bench. A saved environment keeps its own
 * osmem.
 */
#if defined(CONFIG_TARGET_XM510)
#define OPENIPC_OSMEM		"18M"
#elif defined(CONFIG_TARGET_XM550)
#define OPENIPC_OSMEM		"80M"
#elif defined(CONFIG_TARGET_XM530V200)
/* of 128 MiB, as the vendor's own environment: 2 x SC2336 spliced to
 * 2304x2592 with a snapshot fit to 56M, the snapshot fails at 60M */
#define OPENIPC_OSMEM		"48M"
#elif defined(CONFIG_TARGET_XM533)
/* of 64 MiB: a 5 MP SC500AI (2880x1624) with a snapshot fits to 20M, its
 * snapshot fails at 22M */
#define OPENIPC_OSMEM		"20M"
#elif defined(CONFIG_XM535D1)
/* of 64 MiB: 2 x SC2336 spliced to 1920x2160 with a snapshot fits to 22M,
 * its snapshot fails at 24M */
#define OPENIPC_OSMEM		"22M"
#elif defined(CONFIG_XM535D2)
/* of 128 MiB: three cameras' six streams with a snapshot fit to 68M,
 * the snapshot fails at 72M */
#define OPENIPC_OSMEM		"68M"
#elif defined(CONFIG_XM535W1)
/* of 64 MiB: a 5 MP SC500AI with a snapshot fits to 28M, its snapshot
 * fails at 32M */
#define OPENIPC_OSMEM		"28M"
#elif defined(CONFIG_TARGET_XM232)
/* of 64 MiB: 2 x SC2336 spliced to 1920x2160 with a snapshot fits at 32M;
 * at the vendor's 33M the snapshot fails */
#define OPENIPC_OSMEM		"32M"
#elif defined(CONFIG_XM8536D)
/* of 256 MiB: the vendor's own (NBD88X09S-KL), not measured: the NVR has no
 * encoder, so the stream and snapshot measurement does not apply */
#define OPENIPC_OSMEM		"136M"
#elif defined(CONFIG_TARGET_XM8520D)
/* of 128 MiB (LM boards) or 256 MiB (MH): the vendor's own on the LM */
#define OPENIPC_OSMEM		"68M"
#elif defined(CONFIG_XM8536E)
/* of 256 MiB: the vendor's own (NBD88X16S-KL-V3), not measured, as above */
#define OPENIPC_OSMEM		"145M"
#elif defined(CONFIG_TARGET_XM8521DV200)
/* of 256 MiB: the vendor's own */
#define OPENIPC_OSMEM		"100M"
#else
#define OPENIPC_OSMEM		"32M"
#endif

#define OPENIPC_BASEADDR	0x81000000

/* NOR layout, shared with every OpenIPC NOR camera */
#define OPENIPC_KERNADDR	0x50000
#define OPENIPC_KERNSIZE	0x200000
#define OPENIPC_ROOTADDR	0x250000
#define OPENIPC_ROOTSIZE	0x500000

#define OPENIPC_BOOTARGSNFS "mem=\\${osmem} console=ttyAMA0,115200 panic=20 root=/dev/nfs rootfstype=nfs ip=${ipaddr}:::255.255.255.0::eth0 nfsroot=${serverip}:${nfsroot},v3,nolock rw \\${extras}"

/* NOR partition list; the reserved 'mtdparts' variable holds the full
 * "<mtd-id>:<list>" string, the bootargs compose it from mtdids/mtds. */
#define OPENIPC_MTDPARTS "256k(boot),64k(env),2048k(kernel),5120k(rootfs),7168k@0x50000(firmware),-(rootfs_data)"

/* NAND partition list; composed the same way. */
#define OPENIPC_NAND_MTDPARTS "768k(boot),256k(env),-(ubi)"

/*
 * Past bootlimit -- a boot loop: the image is intact, but userspace never
 * comes up healthy, so nothing clears the DRAM counter -- boot the same
 * kernel with "failsafe". openipc-failsafe then brings up network and SSH
 * only, so the camera stays reachable. Firmware without that package ignores
 * the word and boots as usual. Firmware the scan found broken (bootfail)
 * goes to recovery first, as bootflash does. A kernel that does not load
 * leaves the camera at this prompt rather than in a reset loop.
 * OPENIPC_ALTBOOTCMD_RETIRED is the reflash this replaced on the
 * openipc-hisilicon branch; openipc_helper() migrates an environment that
 * still carries it.
 */
#define OPENIPC_ALTBOOTCMD "run fwrecovery; echo \"*** Boot limit exceeded -- entering FAILSAFE (network + SSH only) ***\"; setenv setargs setenv bootargs ${bootargs} failsafe; run setargs; if " OPENIPC_LOADKERNEL "; then bootm ${baseaddr}; fi"
#define OPENIPC_ALTBOOTCMD_RETIRED "echo \"*** Boot limit exceeded -- forcing firmware recovery ***\"; run fwupd"

/* Environment shared by all boot media: identity, network boot, update
 * source selection and the medium-agnostic update commands. The selected
 * medium provides ubfile/ubwrite/ukwrite/urwrite/loadkernel/mtdids/
 * mtdparts/bootargs. */
#define OPENIPC_ENV_COMMON \
	"baseaddr=" __stringify(OPENIPC_BASEADDR) "\0" \
	"osmem=" OPENIPC_OSMEM "\0" \
	"board_name\0" \
	"board=" CONFIG_PRODUCT_SOC "\0" \
	"vendor=" VENDOR "\0" \
	"soc=" CONFIG_PRODUCT_SOC "\0" \
	"socmodel=" CONFIG_PRODUCT_SOCMODEL "\0" \
	"nfsroot=/srv/nfs/" CONFIG_PRODUCT_SOC "\0" \
	"bootargsnfs=" OPENIPC_BOOTARGSNFS "\0" \
	"bootnfs=setenv setargs setenv bootargs ${bootargsnfs}; run setargs; ${source} ${baseaddr} uImage.${soc}; bootm ${baseaddr}\0" \
	"source=tftpboot\0" \
	"srcnet=setenv source tftpboot\0" \
	"srcmmc=setenv source fatload mmc 0\0" \
	"srcusb=usb start; setenv source fatload usb 0\0" \
	"ub=${source} ${baseaddr} ${ubfile} && run ubwrite\0" \
	"uk=if ${source} ${baseaddr} uImage.${soc}; then run ukwrite; elif ${source} ${baseaddr} fitImage.${soc}; then run ukwrite; fi\0" \
	"ur=${source} ${baseaddr} ${urfile} && run urwrite\0" \
	"bootlimit=2\0" \
	"altbootcmd=" OPENIPC_ALTBOOTCMD "\0" \
	"fwrecovery=if env exists bootfail; then run fwupd; sleep 5; reset; fi\0" \
	"bootflash=run fwrecovery; setenv setargs setenv bootargs ${bootargs}; run setargs; run loadkernel; bootm ${baseaddr}; reset\0"

#ifndef CONFIG_ENV_IS_IN_NAND

/* ---------- SPI NOR ---------- */

/* The controller's MTD name in the vendor kernel (drivers/mtd/devices/xmsfc) */
#define SFC "xm_sfc"

#define CONFIG_BOOTARGS "mem=\\${osmem} console=ttyAMA0,115200 panic=20 root=/dev/mtdblock3 rootfstype=squashfs init=/init mtdparts=\\${mtdparts} \\${extras}"

/*
 * Recovery: firmware.bin, the kernel and the rootfs in one image, when the
 * server has one that fits from kernaddr to the end of the chip (fwsize); else
 * the rootfs, then the kernel, the rootfs first so its size selects the NOR
 * schema.
 */
#define OPENIPC_LOADKERNEL "sf probe 0; sf read ${baseaddr} ${kernaddr} ${kernsize}"
#define OPENIPC_ENV_MEDIUM \
	"ubfile=u-boot-" CONFIG_PRODUCT_SOC "-nor.bin\0" \
	"urfile=rootfs.squashfs." CONFIG_PRODUCT_SOC "\0" \
	"kernaddr=" __stringify(OPENIPC_KERNADDR) "\0" \
	"kernsize=" __stringify(OPENIPC_KERNSIZE) "\0" \
	"rootaddr=" __stringify(OPENIPC_ROOTADDR) "\0" \
	"rootsize=" __stringify(OPENIPC_ROOTSIZE) "\0" \
	"mtdslite=setenv kernaddr " __stringify(OPENIPC_KERNADDR) "; setenv kernsize 0x200000; setenv rootaddr 0x250000; setenv rootsize 0x500000\0" \
	"mtdsultimate=setenv kernaddr " __stringify(OPENIPC_KERNADDR) "; setenv kernsize 0x300000; setenv rootaddr 0x350000; setenv rootsize 0xa00000\0" \
	"ubwrite=sf probe 0; sf erase 0x0 ${kernaddr}; sf write ${baseaddr} 0x0 ${filesize}\0" \
	"ukwrite=sf probe 0; sf erase ${kernaddr} ${kernsize}; sf write ${baseaddr} ${kernaddr} ${filesize}\0" \
	"urwrite=sf probe 0; run mtdslite; if itest ${filesize} -gt 500000; then run mtdsultimate; fi; sf erase ${rootaddr} ${rootsize}; sf write ${baseaddr} ${rootaddr} ${filesize}\0" \
	"fwfile=firmware.bin." CONFIG_PRODUCT_SOC "\0" \
	"fwsize=0x7b0000\0" \
	"fwwrite=itest ${filesize} -gt 0 && itest ${filesize} -le ${fwsize} && sf probe 0 && sf erase ${kernaddr} ${fwsize} && sf write ${baseaddr} ${kernaddr} ${filesize}\0" \
	"fwupd=if ${source} ${baseaddr} ${fwfile} && run fwwrite; then true; else run ur; run uk; fi\0" \
	"loadkernel=" OPENIPC_LOADKERNEL "\0" \
	"mtdids=" SFC "\0" \
	"mtds=" OPENIPC_MTDPARTS "\0" \
	"mtdparts=" SFC ":" OPENIPC_MTDPARTS "\0" \
	"bootargs=" CONFIG_BOOTARGS

#else /* CONFIG_ENV_IS_IN_NAND */

/* ---------- SPI NAND ---------- */

#define SFC "nand"

#define CONFIG_BOOTARGS "mem=\\${osmem} console=ttyAMA0,115200 panic=20 init=/init root=ubi0:rootfs rootfstype=ubifs ubi.mtd=2,2048 mtdparts=\\${mtdparts} \\${extras}"

/*
 * The NAND layout is one UBI device after boot and env, holding the UBIFS
 * rootfs with the kernel inside it -- /boot/fitImage, or /boot/uImage on a
 * build without a FIT -- and rootfs_data on the rest. Recovery rewrites the
 * rootfs volume only, sized to the image, with rootfs_data taking the rest.
 */
#define OPENIPC_LOADKERNEL "ubi part ubi; ubifsmount ubi0:rootfs; ubifsload ${baseaddr} /boot/fitImage || ubifsload ${baseaddr} /boot/uImage"
#define OPENIPC_ENV_MEDIUM \
	"fwupd=run ur\0" \
	"ubfile=u-boot-" CONFIG_PRODUCT_SOC "-nand.bin\0" \
	"urfile=rootfs.ubifs." CONFIG_PRODUCT_SOC "\0" \
	"ubwrite=nand erase 0x0 0xc0000; nand write ${baseaddr} 0x0 ${filesize}\0" \
	"urwrite=ubi part ubi; ubi check rootfs && ubi remove rootfs; if ubi create rootfs ${filesize} d; then ubi check rootfs; else ubi remove rootfs_data; ubi create rootfs ${filesize} d; fi; ubi check rootfs_data || ubi create rootfs_data 0 d; ubi write ${baseaddr} rootfs ${filesize}\0" \
	"loadkernel=" OPENIPC_LOADKERNEL "\0" \
	"bootm_size=0x2000000\0" \
	"mtdids=nand0=" SFC "\0" \
	"mtds=" OPENIPC_NAND_MTDPARTS "\0" \
	"mtdparts=" SFC ":" OPENIPC_NAND_MTDPARTS "\0" \
	"bootargs=" CONFIG_BOOTARGS

#endif /* CONFIG_ENV_IS_IN_NAND */

#define CONFIG_BOOTCOMMAND "run bootflash"

#define CONFIG_EXTRA_ENV_SETTINGS \
	OPENIPC_ENV_COMMON \
	OPENIPC_ENV_MEDIUM

#endif /* __OPENIPC_COMMON_H */

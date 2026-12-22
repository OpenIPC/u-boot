/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * OpenIPC's default environment, the same on every SoC family.
 *
 * This file is the one copy: it lives in shared/ on the openipc branch and
 * the build lays it over a family's branch (openipc-<family>). It names no
 * SoC, no family and no driver: what differs between them comes in as the
 * OPENIPC_* parameters below. A family's config header defines them, then
 * includes this file last, and does not define the environment, the
 * bootargs or the boot command itself.
 *
 * A parameter added here gets a default here, so that no family's branch
 * has to change with it.
 *
 * Required:
 *   OPENIPC_VENDOR        the vendor variable, the family's name
 *   OPENIPC_BASEADDR      where kernels and images are loaded
 *   OPENIPC_SFC           the flash's MTD name in the kernel (mtdparts=);
 *                         or OPENIPC_SFC_NOR and OPENIPC_SFC_NAND, where
 *                         one header serves both media
 *   CONFIG_PRODUCT_SOC, CONFIG_PRODUCT_SOCMODEL  (Kconfig)
 *
 * Optional, with the default every family shares:
 *   OPENIPC_OSMEM         the kernel's mem=, e.g. "32M"; without it the
 *                         board sets osmem itself, from the DRAM size
 *   OPENIPC_CONSOLE       the kernel's console=            "ttyS0,115200"
 *   OPENIPC_EARLYCON      an earlycon argument, with its trailing space  ""
 *   OPENIPC_MEMARGS_HEAD  the memory arguments that open the command line
 *                                                        "mem=\\${osmem} "
 *   OPENIPC_MEMARGS_TAIL  and those that close it, with a leading space  ""
 *   OPENIPC_ENV_EXTRA     the family's own variables, "name=value\0"...  ""
 *   OPENIPC_FW_SOC        the SoC in firmware.bin.<soc>   CONFIG_PRODUCT_SOC
 *   OPENIPC_SD_DEV        the card recovery and srcmmc read from, mmc    0
 *   OPENIPC_UBFILE, OPENIPC_UBWRITE  the bootloader image's name and how
 *                         it is written, where the medium's does not fit
 *   OPENIPC_RETIRED_EXTRA the family's own commands that an earlier build
 *                         saved and this one replaced, "name=value\0"...
 *   OPENIPC_BOOTLIMIT     the boot limit; 0 on a model whose boot counter
 *                         cannot work (nothing keeps the count across a
 *                         reset, or nothing can clear it): altbootcmd
 *                         then never runs                                 2
 *   OPENIPC_RAM_MAX_SIZE  how far openipc_ram_size() probes for DRAM
 *                                                       PHYS_SDRAM_1_SIZE
 *   OPENIPC_STALE_MTDIDS  a saved mtdids value of an earlier U-Boot that
 *                         the kernel no longer knows; replaced at boot
 *   OPENIPC_FLASH_READ_HZ  the SPI flash read clock's cap, whatever the
 *                         device tree or a chip table allows        50000000
 *   OPENIPC_FLASH_WRITE_HZ  the cap for everything else: program, erase,
 *                         status and ID                             25000000
 *   OPENIPC_FLASH_WIDTH   data lines a read may use: 1, or 2 for dual output
 *                         (0x3B) where the chip and controller have it and a
 *                         read compares equal; never quad               1
 *   OPENIPC_ENV_KEEP      the variables restore=1 keeps when it resets a
 *                         saved environment to the defaults; "name*" is a
 *                         prefix                     network, wlan, ptz_, ...
 *
 * The medium is where the environment is, unless the header names one
 * (OPENIPC_SPI_NOR, OPENIPC_SPI_NAND or OPENIPC_MMC):
 *
 *   SPI NOR: the layout every OpenIPC NOR camera shares; the boot
 *     partition ends at OPENIPC_ENV_OFFSET, ubwrite's limit.
 *     OPENIPC_ENV_OFFSET  the environment's offset; a build that keeps
 *                         none in flash (one started from RAM) still
 *                         knows where it is       CONFIG_ENV_OFFSET, else 0x40000
 *     OPENIPC_KERNADDR                          0x50000
 *     OPENIPC_ROOTADDR_LITE, _ULTIMATE          0x250000, 0x350000
 *     OPENIPC_MTDPARTS                          the list below
 *   SPI NAND (CONFIG_ENV_IS_IN_NAND):
 *     OPENIPC_NAND_MTDPARTS  partition list, ending in "-(ubi)"
 *                                               "768k(boot),256k(env),-(ubi)"
 *     OPENIPC_NAND_UBI_MTD   the ubi partition's index, for ubi.mtd=     2
 *     OPENIPC_NAND_BOOT_SIZE the boot partition's size: ubwrite's limit
 *                                                                  0xc0000
 *   eMMC and SD card (CONFIG_ENV_IS_IN_MMC), all required:
 *     OPENIPC_EMMC_DEV       its U-Boot mmc number, the same as the
 *                            kernel's mmcblk one (as OPENIPC_SD_DEV is)
 *     OPENIPC_MMC_PARTS      the eMMC's partition list (blkdevparts=)
 *     OPENIPC_MMC_KERNEL_BLK, OPENIPC_MMC_KERNEL_BLKS, OPENIPC_MMC_KERNEL_SIZE
 *                            its kernel partition, in blocks and bytes
 *     OPENIPC_MMC_ROOT_PART, OPENIPC_MMC_ROOT_BLK
 *                            its root partition: number in the list, block
 *     OPENIPC_KERNEL_ADDR, OPENIPC_FDT_ADDR, OPENIPC_FDTFILE
 *                            the card's Image and device tree (booti)
 */

#ifndef __OPENIPC_COMMON_H
#define __OPENIPC_COMMON_H

#include <linux/stringify.h>

/* ---------- The medium ---------- */

#if !defined(OPENIPC_MMC) && !defined(OPENIPC_SPI_NAND) && \
	!defined(OPENIPC_SPI_NOR)
#if defined(CONFIG_ENV_IS_IN_MMC)
#define OPENIPC_MMC
#elif defined(CONFIG_ENV_IS_IN_NAND)
#define OPENIPC_SPI_NAND
#else
#define OPENIPC_SPI_NOR
#endif
#endif

/* ---------- Defaults ---------- */

/*
 * Default network configuration: 192.168.1.10/24, gateway 192.168.1.1,
 * server 192.168.1.107. Kconfig symbols since mainline v2023.01
 * (USE_IPADDR and IPADDR, ...): there shared/openipc/common.config sets
 * them and these stay out of the way.
 */
#if !defined(CONFIG_USE_IPADDR) && !defined(CONFIG_IPADDR)
#define CONFIG_IPADDR		192.168.1.10
#define CONFIG_SERVERIP		192.168.1.107
#define CONFIG_NETMASK		255.255.255.0
#define CONFIG_GATEWAYIP	192.168.1.1
#endif

/* The name the family's header had for it before OPENIPC_VENDOR */
#ifndef OPENIPC_VENDOR
#define OPENIPC_VENDOR		VENDOR
#endif

#ifndef OPENIPC_CONSOLE
#define OPENIPC_CONSOLE "ttyS0,115200"
#endif

/*
 * A kernel argument that starts the console before the serial driver loads,
 * for a SoC whose header names its UART. Without it, a kernel that stops in
 * setup_arch() prints nothing after "Starting kernel ..." (u-boot#67). It
 * carries its own trailing space.
 */
#ifndef OPENIPC_EARLYCON
#define OPENIPC_EARLYCON ""
#endif

/*
 * What the kernel is told about memory: mem=${osmem} unless the family's
 * kernels take something else (a media memory region beside it, or the
 * vendor's own arguments in mem='s place).
 */
#ifndef OPENIPC_MEMARGS_HEAD
#define OPENIPC_MEMARGS_HEAD "mem=\\${osmem} "
#endif
#ifndef OPENIPC_MEMARGS_TAIL
#define OPENIPC_MEMARGS_TAIL ""
#endif

#ifndef OPENIPC_ENV_OSMEM
#ifdef OPENIPC_OSMEM
#define OPENIPC_ENV_OSMEM "osmem=" OPENIPC_OSMEM "\0"
#else
#define OPENIPC_ENV_OSMEM ""
#endif
#endif

#ifndef OPENIPC_ENV_EXTRA
#define OPENIPC_ENV_EXTRA ""
#endif

/*
 * The boot limit: starts without the firmware clearing the boot counter
 * before altbootcmd runs in bootcmd's place. 0 where the counter cannot
 * work, which U-Boot takes for no limit.
 */
#ifndef OPENIPC_FLASH_READ_HZ
#define OPENIPC_FLASH_READ_HZ	50000000
#endif
#ifndef OPENIPC_FLASH_WRITE_HZ
#define OPENIPC_FLASH_WRITE_HZ	25000000
#endif
#ifndef OPENIPC_FLASH_WIDTH
#define OPENIPC_FLASH_WIDTH	1
#endif

#ifndef OPENIPC_BOOTLIMIT
#define OPENIPC_BOOTLIMIT 2
#endif

#ifndef OPENIPC_ENV_KEEP
#define OPENIPC_ENV_KEEP "ethaddr ipaddr serverip netmask gatewayip osmem rmem " \
	"extras dtoverlay upgrade sensor* wlan* wifipdn vtun wg_* ssh_key netmode " \
	"netaddr_fallback zram sdio_* sd_cd_gpio sd_power_gpio gpio_mmc gpio_motors " \
	"pinmux motor_params ad_* xmispd vo_intf ptz_* resolution sdktype " \
	"osmem_default devid manufacturer debug showlogo " \
	"nogmac_auto mdio_intf phy_addr use_mdio gpiomap phytype phyreset mma_size"
#endif

/*
 * The whole-firmware image of the split NOR layout, as the firmware build
 * names it: firmware.bin.<its SoC model>. That is the SoC, unless the
 * firmware builds one image for a family; the header of such a SoC names
 * the family.
 */
#ifndef OPENIPC_FW_SOC
#define OPENIPC_FW_SOC CONFIG_PRODUCT_SOC
#endif

/* The card recovery and srcmmc read from (mmc 0 unless the board says) */
#ifndef OPENIPC_SD_DEV
#define OPENIPC_SD_DEV 0
#endif

/*
 * The NOR layout: the boot partition, the environment after it, and the
 * firmware after that at OPENIPC_KERNADDR, with the rootfs slots of the
 * fixed lite (2 MiB kernel) and ultimate (3 MiB kernel) layouts. A SoC
 * whose boot partition is not 256 KiB gives its own -- as literals: they
 * are spelled into the default environment.
 */
#ifndef OPENIPC_ENV_OFFSET
#ifdef CONFIG_ENV_OFFSET
#define OPENIPC_ENV_OFFSET	CONFIG_ENV_OFFSET
#else
#define OPENIPC_ENV_OFFSET	0x40000
#endif
#endif
#ifndef OPENIPC_KERNADDR
#define OPENIPC_KERNADDR	0x50000
#endif
#ifndef OPENIPC_ROOTADDR_LITE
#define OPENIPC_ROOTADDR_LITE	0x250000
#endif
#ifndef OPENIPC_ROOTADDR_ULTIMATE
#define OPENIPC_ROOTADDR_ULTIMATE 0x350000
#endif
/* The two fixed layouts' variables; the default environment has lite's */
#define OPENIPC_MTDS_LITE "kernaddr=" __stringify(OPENIPC_KERNADDR) "\0kernsize=0x200000\0rootaddr=" __stringify(OPENIPC_ROOTADDR_LITE) "\0rootsize=0x500000\0"
#define OPENIPC_MTDS_SET(rootaddr, kernsize, rootsize) \
	"setenv kernaddr " __stringify(OPENIPC_KERNADDR) "; setenv kernsize " kernsize "; setenv rootaddr " __stringify(rootaddr) "; setenv rootsize " rootsize

/* NOR partition list; the reserved 'mtdparts' variable holds the full
 * "<mtd-id>:<list>" string, the bootargs compose it from mtdids/mtds. */
#ifndef OPENIPC_MTDPARTS
#define OPENIPC_MTDPARTS "256k(boot),64k(env),2048k(kernel),5120k(rootfs),7168k@0x50000(firmware),-(rootfs_data)"
#endif

/* NAND partition list; composed the same way. The environment is the
 * 'env' partition: CONFIG_ENV_OFFSET 0xc0000, CONFIG_ENV_SIZE and
 * CONFIG_ENV_RANGE 0x40000. */
#ifndef OPENIPC_NAND_MTDPARTS
#define OPENIPC_NAND_MTDPARTS "768k(boot),256k(env),-(ubi)"
#endif
#ifndef OPENIPC_NAND_UBI_MTD
#define OPENIPC_NAND_UBI_MTD 2
#endif
#ifndef OPENIPC_NAND_BOOT_SIZE
#define OPENIPC_NAND_BOOT_SIZE 0xc0000
#endif

/* The flash's MTD name: one, or one per medium */
#ifndef OPENIPC_SFC
#ifdef OPENIPC_SPI_NAND
#define OPENIPC_SFC OPENIPC_SFC_NAND
#else
#define OPENIPC_SFC OPENIPC_SFC_NOR
#endif
#endif

/* The images an update fetches: the bootloader's and the rootfs's, named
 * after the medium (OPENIPC_MEDIUM_NAME, OPENIPC_ROOTFS_TYPE) */
#ifndef OPENIPC_UBFILE
#define OPENIPC_UBFILE "u-boot-" CONFIG_PRODUCT_SOC "-" OPENIPC_MEDIUM_NAME ".bin"
#endif
#define OPENIPC_ENV_FILES \
	"ubfile=" OPENIPC_UBFILE "\0" \
	"urfile=rootfs." OPENIPC_ROOTFS_TYPE "." CONFIG_PRODUCT_SOC "\0"

/* What boots the loaded kernel (the MMC medium has its own) */
#ifndef OPENIPC_BOOTKERNEL
#define OPENIPC_BOOTKERNEL "bootm ${baseaddr}"
#endif

/* ---------- Every medium ---------- */

/* The kernel command line: the same around what names the root */
#define OPENIPC_ARGS(root) \
	OPENIPC_MEMARGS_HEAD OPENIPC_EARLYCON "console=" OPENIPC_CONSOLE " panic=20 " root OPENIPC_MEMARGS_TAIL " dtoverlay=\\${dtoverlay} \\${extras}"

#define OPENIPC_BOOTARGSNFS OPENIPC_ARGS("root=/dev/nfs rootfstype=nfs ip=${ipaddr}:::255.255.255.0::eth0 nfsroot=${serverip}:${nfsroot},v3,nolock rw")

/*
 * Past bootlimit -- a boot loop: the image may be intact, but userspace
 * never comes up healthy, so nothing clears the DRAM counter. altbootcmd
 * then runs in place of bootcmd. It first turns the network console's
 * output on (OPENIPC_NETCON_OUT, below), so that a camera with no UART
 * attached says what happens to it, then goes on in two steps.
 *
 * First, recovery over the network (OPENIPC_NETRECOVERY): a script the
 * camera's owner left on the server is fetched and run,
 *   recovery-${machex}.scr  this camera's: machex is ethaddr without its
 *                           colons, in lower case (recovery-0a1b2c3d4e5f.scr),
 *                           which openipc_helper() sets at every boot; a
 *                           camera with no address of its own has none
 *   recovery-${soc}.scr     else every camera's of this SoC
 * a U-Boot script image (mkimage -T script -d recovery.txt
 * recovery-<soc>.scr) holding whatever puts the camera right, most likely
 * "run fwupd" or the update commands by hand. It comes through ${source}:
 * TFTP, or a card or stick after run srcmmc or srcusb was saved. When the
 * script ran the boot counter is cleared and the camera starts over, as
 * after a good boot. "Ran" is what `source` returns: a file that is not a
 * script image, or whose CRC fails, did not; of the script's own commands
 * only the last line counts, and the empty one after a final newline
 * counts as well. netretry=no keeps a camera with no server from
 * asking for ever: it gives up and goes on. The default environment has
 * it too (OPENIPC_ENV_NET); it is set here as well, for the environment
 * an older U-Boot saved, which has not.
 *
 * With no script, or one that failed, the failsafe as before
 * (OPENIPC_FAILSAFE): boot the same kernel with "failsafe".
 * openipc-failsafe then brings up network and SSH only, so the camera
 * stays reachable. Firmware without that package ignores the word and
 * boots as usual. Firmware the scan found broken (bootfail) goes to
 * fwrecovery first, as bootflash does. A kernel that does not load leaves
 * the camera at this prompt rather than in a reset loop.
 *
 * The two fetches are two ifs, not "a && b || c": the shell has no
 * precedence between && and ||, and skips c when a fails.
 *
 * Both are spelled out in altbootcmd, and the kernel is loaded inline
 * (OPENIPC_LOADKERNEL), not through variables: a saved environment is not
 * merged with new defaults, so one saved by an older U-Boot would get the
 * new altbootcmd (the retired list) and none of the variables it ran.
 *
 * Retired: the failsafe alone, and before it a reflash
 * (OPENIPC_ALTBOOTCMD_RETIRED), which needed a server or card the field
 * does not have and parked the camera at the prompt with no kernel.
 */
#define OPENIPC_NETRECOVERY "setenv netretry no; setenv recfound; if env exists machex; then ${source} ${baseaddr} recovery-${machex}.scr && setenv recfound 1; fi; if env exists recfound; then true; else ${source} ${baseaddr} recovery-${soc}.scr && setenv recfound 1; fi; if env exists recfound; then setenv recfound; if source ${baseaddr}; then echo \"*** Recovery script done: clearing the boot counter and starting over ***\"; bootcount reset; reset; fi; echo \"*** Recovery script failed ***\"; fi"
#define OPENIPC_FAILSAFE "run fwrecovery; echo \"*** Boot limit exceeded -- entering FAILSAFE (network + SSH only) ***\"; setenv setargs setenv bootargs ${bootargs} failsafe; run setargs; if " OPENIPC_LOADKERNEL "; then " OPENIPC_BOOTKERNEL "; fi"
#define OPENIPC_ALTBOOTCMD_QUIET "echo \"*** Boot limit exceeded -- looking for a recovery script ***\"; " OPENIPC_NETRECOVERY "; " OPENIPC_FAILSAFE
#define OPENIPC_ALTBOOTCMD OPENIPC_NETCON_ALT OPENIPC_ALTBOOTCMD_QUIET
#define OPENIPC_ALTBOOTCMD_RETIRED "echo \"*** Boot limit exceeded -- forcing firmware recovery ***\"; run fwupd"

/*
 * Firmware the scan found broken (bootfail): fetch a new one (fwupd) and
 * reset, retrying until the server has it. Not when urwrite could not
 * attach the UBI partition (ubifail): the next try would fail the same
 * way, so U-Boot stays at the prompt. A U-Boot with no network, MMC
 * or USB cannot fetch anything, and that reset would loop forever: there it
 * says so and stays at the prompt, where an image loaded over the serial
 * line (loady ${baseaddr}) goes in with run urwrite or run ubwrite.
 *
 * The boot itself (OPENIPC_BOOT): a kernel that does not load leaves
 * U-Boot at the prompt, where a reset would only load it again. One that
 * loads but does not start resets, and comes to altbootcmd past bootlimit,
 * which does not reset. OPENIPC_BOOT_UNCHECKED is the boot before it looked
 * at what loadkernel returned.
 */
#define OPENIPC_BOOT_ARGS "setenv setargs setenv bootargs ${bootargs}; run setargs; "
#define OPENIPC_BOOT \
	OPENIPC_BOOT_ARGS "if run loadkernel; then bootm ${baseaddr}; reset; fi; echo \"*** The kernel did not load: staying at the prompt ***\""
#define OPENIPC_BOOT_UNCHECKED \
	OPENIPC_BOOT_ARGS "run loadkernel; bootm ${baseaddr}; reset"

#define OPENIPC_BOOTFLASH_FETCH(boot) \
	"bootflash=run fwrecovery; " boot "\0"
#define OPENIPC_BOOTFLASH_PROMPT(boot) \
	"bootflash=if env exists bootfail; then run fwrecovery; else " boot "; fi\0"

#define OPENIPC_RECOVERY_FETCH \
	"fwrecovery=if env exists bootfail; then " OPENIPC_FWUPD_RESET "; fi\0" \
	OPENIPC_BOOTFLASH_FETCH(OPENIPC_BOOT)
#define OPENIPC_RECOVERY_PROMPT \
	"fwrecovery=if env exists bootfail; then echo \"*** Firmware broken, and this U-Boot has no network, MMC or USB to recover it from: staying at the prompt (loady ${baseaddr}, then run urwrite) ***\"; fi\0" \
	OPENIPC_BOOTFLASH_PROMPT(OPENIPC_BOOT)

/*
 * What earlier builds saved for commands since replaced, as "name=value\0"
 * pairs: openipc_helper() puts today's default in place of a saved value
 * that is exactly one of these (an edited one stays), so a board that saved
 * its environment under an older U-Boot gets the fixes. Both recovery
 * variants are listed: a board whose U-Boot gained (or lost) a medium to
 * recover from takes the other one; the one that is today's default is left
 * as it is. And both as they were before the boot checked the load.
 * fwrecovery as it was while it turned the network console's output on
 * (an empty flash then broadcast every TFTP progress mark of the firmware
 * it fetched), and altbootcmd before it took that over.
 */
#define OPENIPC_RETIRED_COMMON \
	"altbootcmd=" OPENIPC_ALTBOOTCMD_RETIRED "\0" \
	"altbootcmd=" OPENIPC_FAILSAFE "\0" \
	"altbootcmd=" OPENIPC_ALTBOOTCMD_QUIET "\0" \
	OPENIPC_RECOVERY_FETCH OPENIPC_RECOVERY_PROMPT \
	"fwrecovery=if env exists bootfail; then " OPENIPC_NETCON_OUT "; run fwupd; sleep 5; reset; fi\0" \
	OPENIPC_BOOTFLASH_FETCH(OPENIPC_BOOT_UNCHECKED) \
	OPENIPC_BOOTFLASH_PROMPT(OPENIPC_BOOT_UNCHECKED)

#if defined(OPENIPC_MMC)
#define OPENIPC_RECOVERY OPENIPC_RECOVERY_MMC
#elif defined(CONFIG_CMD_NET) || defined(CONFIG_MMC) || defined(CONFIG_USB_STORAGE)
#define OPENIPC_RECOVERY OPENIPC_RECOVERY_FETCH
#else
#define OPENIPC_RECOVERY OPENIPC_RECOVERY_PROMPT
#endif

/*
 * A server that is not there must cost seconds, not minutes, and never hang
 * the boot: netretry=no gives up where U-Boot would start again for ever;
 * a TFTP transfer that stalls is resent after tftptimeout (ms) and dropped
 * after tftptimeoutcountmax of those in a row. A host that does not answer
 * at all is ARP's, which has no variables: shared/openipc/common.config
 * sets CONFIG_ARP_TIMEOUT and CONFIG_NET_RETRY_COUNT, 5 tries a second
 * apart.
 *
 * The network console (doc/usage/netconsole.rst): U-Boot's console over
 * UDP port 6666, beside the serial one.
 *   altbootcmd     output only, past the boot limit, so that a camera with
 *                  no UART attached says what happens to it. Broadcast (no
 *                  ncip): it needs no ARP and no server, so it costs
 *                  nothing where nobody listens; any host on the network
 *                  sees it with a listener on UDP 6666 that takes
 *                  broadcasts (U-Boot's tools/ncb). Input stays off:
 *                  nothing authenticates the network console. Not on an
 *                  empty flash or a broken image (fwrecovery): that is a
 *                  first install, and the console would send a broadcast
 *                  for every progress mark of the firmware it fetches.
 *                  Unless the install keeps failing: each failed try
 *                  resets, which the boot counter counts, so past the
 *                  limit altbootcmd runs, and its failsafe runs
 *                  fwrecovery with the console on.
 *   run netcon     output and input, to and from ${serverip} alone, for
 *                  whoever asks: at the prompt, or from a recovery script.
 *                  "nc -u -l -p 6666" on the server. This one is unicast
 *                  and waits for the server's ARP reply at every line: with
 *                  no server there the console all but stops.
 * Broadcast output goes on while a transfer runs: TFTP's progress marks
 * go out too. Unicast output waits for the server's ARP reply, and while a
 * transfer runs, before that reply came, it is dropped.
 * In RAM only, unless someone saves the environment after it.
 */
#define OPENIPC_NETCON_OUT "setenv stdout serial,nc; setenv stderr serial,nc"
#ifdef CONFIG_NETCONSOLE
#define OPENIPC_NETCON_ALT OPENIPC_NETCON_OUT "; "
#else
#define OPENIPC_NETCON_ALT ""
#endif
#ifdef CONFIG_CMD_NET
#define OPENIPC_ENV_NET \
	"netretry=no\0" \
	"tftptimeout=1000\0" \
	"tftptimeoutcountmax=10\0" \
	"netcon=setenv ncip ${serverip}; " OPENIPC_NETCON_OUT "; setenv stdin serial,nc\0"
#else
#define OPENIPC_ENV_NET ""
#endif

/* Environment shared by all boot media: identity, network boot, update
 * source selection and the medium-agnostic update commands. The selected
 * medium provides ubfile/ubwrite/ukwrite/urwrite/loadkernel/mtdids/
 * mtdparts/bootargs. */
#define OPENIPC_ENV_COMMON \
	"baseaddr=" __stringify(OPENIPC_BASEADDR) "\0" \
	OPENIPC_ENV_OSMEM \
	"board_name\0" \
	"board=" CONFIG_PRODUCT_SOC "\0" \
	"vendor=" OPENIPC_VENDOR "\0" \
	"soc=" CONFIG_PRODUCT_SOC "\0" \
	"socmodel=" CONFIG_PRODUCT_SOCMODEL "\0" \
	"nfsroot=/srv/nfs/" CONFIG_PRODUCT_SOC "\0" \
	"bootargsnfs=" OPENIPC_BOOTARGSNFS "\0" \
	"bootnfs=setenv setargs setenv bootargs ${bootargsnfs}; run setargs; ${source} ${baseaddr} uImage.${soc}; bootm ${baseaddr}\0" \
	"source=tftpboot\0" \
	"srcnet=setenv source tftpboot\0" \
	OPENIPC_ENV_NET \
	"srcmmc=setenv source fatload mmc " __stringify(OPENIPC_SD_DEV) "\0" \
	"srcusb=usb start; setenv source fatload usb 0\0" \
	"ub=${source} ${baseaddr} ${ubfile} && run ubwrite\0" \
	"uk=if ${source} ${baseaddr} uImage.${soc}; then run ukwrite; elif ${source} ${baseaddr} fitImage.${soc}; then run ukwrite; fi\0" \
	"ur=${source} ${baseaddr} ${urfile} && run urwrite\0" \
	"bootlimit=" __stringify(OPENIPC_BOOTLIMIT) "\0" \
	"altbootcmd=" OPENIPC_ALTBOOTCMD "\0" \
	OPENIPC_RECOVERY

#if defined(OPENIPC_MMC)

/* ---------- eMMC and SD card ---------- */

/*
 * The firmware boots from the card when it carries one (FAT p1 Image, the
 * firmware's SD image), else from the eMMC; firmware_scan()
 * (common/openipc.c) looks every boot and sets, in RAM, medium (sd or
 * emmc) and rootargs (root=, and the eMMC's blkdevparts=). loadkernel and
 * the boot go through ${medium}load and ${medium}boot: booti of the
 * card's Image and device tree, or bootm of the eMMC's kernel partition
 * (a uImage or FIT).
 */
#define OPENIPC_BOOTARGS OPENIPC_ARGS("\\${rootargs} rootfstype=ext4 rw rootwait")

#define OPENIPC_LOADKERNEL "run ${medium}load"
#undef OPENIPC_BOOTKERNEL
#define OPENIPC_BOOTKERNEL "run ${medium}boot"

#define OPENIPC_MEDIUM_NAME "emmc"
#define OPENIPC_ROOTFS_TYPE "ext4"
#ifndef OPENIPC_UBWRITE
#define OPENIPC_UBWRITE "echo ubwrite: the eMMC boot partition needs the OpenIPC first stage, not built yet; nothing written"
#endif

/*
 * No firmware on either: stay at the prompt. Nothing is fetched and
 * written by itself: until the eMMC has OpenIPC's layout, it holds the
 * board's own firmware. A card's firmware that does not load or boot
 * falls back to the eMMC's when the scan found one there too (emmcargs);
 * what does not boot then leaves U-Boot at the prompt, not in a reset
 * loop. setargs keeps ${rootargs} unexpanded, so it is run again for the
 * eMMC.
 */
#define OPENIPC_RECOVERY_MMC \
	"fwrecovery=if env exists bootfail; then echo \"*** No firmware on the SD card (Image and the device tree on its first partition) or the eMMC: staying at the prompt ***\"; fi\0" \
	"bootflash=if env exists bootfail; then run fwrecovery; else setenv setargs setenv bootargs ${bootargs}; run setargs; run loadkernel && " OPENIPC_BOOTKERNEL "; " \
	"if test \"${medium}\" = sd && env exists emmcargs; then echo \"*** The firmware on the SD card did not boot: trying the eMMC ***\"; setenv medium emmc; setenv rootargs ${emmcargs}; run setargs; run loadkernel && " OPENIPC_BOOTKERNEL "; fi; " \
	"echo \"*** The firmware on ${medium} did not boot: staying at the prompt ***\"; fi\0"

/* A write of ${filesize} bytes from ${baseaddr} to the eMMC block <blk>,
 * at most <max> bytes. A write that fails is the command's result. */
#define OPENIPC_MMC_WRITE(what, blk, max) \
	"if itest ${filesize} -gt 0 && itest ${filesize} -le " __stringify(max) "; then " \
	"setexpr mmcblks ${filesize} + 0x1ff; setexpr mmcblks ${mmcblks} / 0x200; " \
	"mmc dev " __stringify(OPENIPC_EMMC_DEV) " && mmc write ${baseaddr} " __stringify(blk) " ${mmcblks} && setenv mmcblks; " \
	"else echo " what ": ${filesize} bytes do not fit, nothing written; fi"

#define OPENIPC_ENV_MEDIUM \
	"fwupd=run ur; run uk\0" \
	OPENIPC_ENV_FILES \
	"ubwrite=" OPENIPC_UBWRITE "\0" \
	"ukwrite=" OPENIPC_MMC_WRITE("ukwrite", OPENIPC_MMC_KERNEL_BLK, OPENIPC_MMC_KERNEL_SIZE) "\0" \
	"urwrite=" OPENIPC_MMC_WRITE("urwrite", OPENIPC_MMC_ROOT_BLK, 0x7fffffff) "\0" \
	"kernel_addr_r=" __stringify(OPENIPC_KERNEL_ADDR) "\0" \
	"fdt_addr_r=" __stringify(OPENIPC_FDT_ADDR) "\0" \
	"fdtfile=" OPENIPC_FDTFILE "\0" \
	"sdload=fatload mmc " __stringify(OPENIPC_SD_DEV) ":1 ${kernel_addr_r} Image && fatload mmc " __stringify(OPENIPC_SD_DEV) ":1 ${fdt_addr_r} ${fdtfile}\0" \
	"sdboot=booti ${kernel_addr_r} - ${fdt_addr_r}\0" \
	"emmcload=mmc dev " __stringify(OPENIPC_EMMC_DEV) " && mmc read ${baseaddr} " __stringify(OPENIPC_MMC_KERNEL_BLK) " " __stringify(OPENIPC_MMC_KERNEL_BLKS) "\0" \
	"emmcboot=bootm ${baseaddr}\0" \
	"loadkernel=" OPENIPC_LOADKERNEL "\0" \
	"mmcparts=mmcblk" __stringify(OPENIPC_EMMC_DEV) ":" OPENIPC_MMC_PARTS "\0" \
	"bootargs=" OPENIPC_BOOTARGS

#elif defined(OPENIPC_SPI_NOR)

/* ---------- SPI NOR ---------- */

#define OPENIPC_BOOTARGS OPENIPC_ARGS("root=/dev/mtdblock3 rootfstype=squashfs init=/init mtdparts=\\${mtdparts}")

#define OPENIPC_MEDIUM_NAME "nor"
#define OPENIPC_ROOTFS_TYPE "squashfs"
/* ubwrite keeps to the boot partition: the environment after it stays */
#ifndef OPENIPC_UBWRITE
#define OPENIPC_UBWRITE "if itest ${filesize} -gt 0 && itest ${filesize} -le " __stringify(OPENIPC_ENV_OFFSET) "; then sf probe 0 && sf erase 0x0 " __stringify(OPENIPC_ENV_OFFSET) " && sf write ${baseaddr} 0x0 ${filesize}; else echo ubwrite: ${filesize} bytes do not fit the boot partition, nothing written; fi"
#endif

/*
 * ukwrite and urwrite keep to their slots too: a kernel past its slot would
 * overwrite the rootfs, a rootfs past its slot rootfs_data. Only a nonempty
 * image that fits ${kernsize} or ${rootsize} is written, urwrite's after
 * its size picked the layout.
 */
#define OPENIPC_NOR_WRITE(what, part, addr, size) \
	"if itest ${filesize} -gt 0 && itest ${filesize} -le ${" size "}; then sf probe 0 && sf erase ${" addr "} ${" size "} && sf write ${baseaddr} ${" addr "} ${filesize}; else echo " what ": ${filesize} bytes do not fit the " part " partition, nothing written; fi"
#define OPENIPC_NOR_PICK_LAYOUT \
	"run mtdslite; if itest ${filesize} -gt 500000; then run mtdsultimate; fi; "

/* ubwrite before it kept to the boot partition (it erased the env too);
 * ukwrite and urwrite before they kept to their slots */
#define OPENIPC_RETIRED_MEDIUM \
	"ubwrite=sf probe 0; sf erase 0x0 ${kernaddr}; sf write ${baseaddr} 0x0 ${filesize}\0" \
	"ukwrite=sf probe 0; sf erase ${kernaddr} ${kernsize}; sf write ${baseaddr} ${kernaddr} ${filesize}\0" \
	"urwrite=sf probe 0; " OPENIPC_NOR_PICK_LAYOUT "sf erase ${rootaddr} ${rootsize}; sf write ${baseaddr} ${rootaddr} ${filesize}\0"

/*
 * Recovery: firmware.bin, the kernel and the rootfs in one image, when the
 * server has one that fits from kernaddr to the end of the chip (fwsize); else
 * the rootfs, then the kernel, the rootfs first so its size selects the NOR
 * schema.
 */
#define OPENIPC_LOADKERNEL "sf probe 0; sf read ${baseaddr} ${kernaddr} ${kernsize}"
#define OPENIPC_ENV_MEDIUM \
	OPENIPC_ENV_FILES \
	OPENIPC_MTDS_LITE \
	"mtdslite=" OPENIPC_MTDS_SET(OPENIPC_ROOTADDR_LITE, "0x200000", "0x500000") "\0" \
	"mtdsultimate=" OPENIPC_MTDS_SET(OPENIPC_ROOTADDR_ULTIMATE, "0x300000", "0xa00000") "\0" \
	"ubwrite=" OPENIPC_UBWRITE "\0" \
	"ukwrite=" OPENIPC_NOR_WRITE("ukwrite", "kernel", "kernaddr", "kernsize") "\0" \
	"urwrite=" OPENIPC_NOR_PICK_LAYOUT OPENIPC_NOR_WRITE("urwrite", "rootfs", "rootaddr", "rootsize") "\0" \
	"fwfile=firmware.bin." OPENIPC_FW_SOC "\0" \
	"fwsize=0x7b0000\0" \
	"fwwrite=itest ${filesize} -gt 0 && itest ${filesize} -le ${fwsize} && sf probe 0 && sf erase ${kernaddr} ${fwsize} && sf write ${baseaddr} ${kernaddr} ${filesize}\0" \
	"fwupd=if ${source} ${baseaddr} ${fwfile} && run fwwrite; then true; else run ur; run uk; fi\0" \
	"loadkernel=" OPENIPC_LOADKERNEL "\0" \
	"mtdids=" OPENIPC_SFC "\0" \
	"mtds=" OPENIPC_MTDPARTS "\0" \
	"mtdparts=" OPENIPC_SFC ":" OPENIPC_MTDPARTS "\0" \
	"bootargs=" OPENIPC_BOOTARGS

#else /* OPENIPC_SPI_NAND */

/* ---------- SPI NAND ---------- */

#define OPENIPC_BOOTARGS OPENIPC_ARGS("init=/init root=ubi0:rootfs rootfstype=ubifs ubi.mtd=" __stringify(OPENIPC_NAND_UBI_MTD) ",2048 mtdparts=\\${mtdparts}")

/*
 * The NAND layout is one UBI device after boot and env, holding the UBIFS
 * rootfs with the kernel inside it -- /boot/fitImage, or /boot/uImage on a
 * build without a FIT -- and rootfs_data on the rest. No flash is set aside
 * for a kernel. This is the layout the firmware's NAND packages (rootfs.ubi,
 * rootfs.ubifs) and openipc.org's installs write; only the partitions
 * before ubi differ where the vendor's first stage needs them.
 *
 * urwrite puts an image in the rootfs volume, with rootfs_data taking the
 * rest: only on a UBI partition that attaches (one that does not, another
 * firmware's UBI, is left alone until someone erases it with nand
 * erase.part ubi, and ubifail tells fwrecovery), only a whole UBIFS image
 * made for this UBI device (fwfit ubifs), only if it fits (fwfit rootfs),
 * all asked before anything is removed.
 * The volume is made anew, as UBI volumes cannot be resized. Beside an
 * existing rootfs_data it is the image plus 4 MiB of headroom, as the
 * firmware's rootfs.ubi and sysupgrade make it, so the next image can grow
 * that much; without room for the headroom, the image alone; if even that
 * does not fit, rootfs_data is dropped. With no rootfs_data yet it is the
 * image alone, and the rest is left to the rootfs_data created next.
 *
 * Each `ubi create` comes after fwfit free said it fits: a create that
 * fails for space returns a negative errno, which the shell takes for
 * `exit`, and the script would stop there, the old rootfs gone and nothing
 * written. The card's recovery does the same in C (rootfs_install() in
 * common/openipc.c). ubwrite asks fwfit first that the image fits the boot
 * partition's good blocks.
 */

#define OPENIPC_MEDIUM_NAME "nand"
#define OPENIPC_ROOTFS_TYPE "ubifs"

/*
 * ubwrite: the image is the boot partition's, from flash 0, when it fits
 * (<fits>: the size, and with fwfit the good blocks). A family whose first
 * stage has places of its own there gives its OPENIPC_UBWRITE.
 */
#define OPENIPC_NAND_UBWRITE(fits, then, what) \
	"if itest ${filesize} -gt 0 && itest ${filesize} -le " fits "; then nand erase.part boot" then " nand write ${baseaddr} boot ${filesize}; else echo ubwrite: ${filesize} bytes do not fit the " what "boot partition, nothing written; fi"

#ifndef OPENIPC_UBWRITE
#define OPENIPC_UBWRITE OPENIPC_NAND_UBWRITE(__stringify(OPENIPC_NAND_BOOT_SIZE) " && fwfit boot ${filesize}", " &&", "")
#endif

/*
 * urwrite's pieces, and urwrite as earlier builds had it: before fwfit,
 * with and without the headroom, and with fwfit rootfs alone. All three
 * stopped where a volume could not be created, the old rootfs removed.
 * Then with both fwfit, and one answer for a partition that does not
 * attach and an image that does not fit: fwrecovery fetched it again and
 * reset, for ever.
 */
#define OPENIPC_UR_REMOVE "ubi check rootfs && ubi remove rootfs; "
#define OPENIPC_UR_CREATE "if ubi create rootfs ${filesize} d; then ubi check rootfs; else ubi remove rootfs_data; ubi create rootfs ${filesize} d; fi; "
#define OPENIPC_UR_CREATE_HEADROOM "setexpr ursize ${filesize} + 0x400000; ubi check rootfs_data || setenv ursize ${filesize}; if ubi create rootfs ${ursize} d; then true; elif ubi create rootfs ${filesize} d; then true; else ubi remove rootfs_data; ubi create rootfs ${filesize} d; fi; setenv ursize; "
#define OPENIPC_UR_DATA "ubi check rootfs_data || ubi create rootfs_data 0 d; "
#define OPENIPC_UR_WRITE "ubi write ${baseaddr} rootfs ${filesize}"
/* the headroom beside a rootfs_data, else the image alone, else without
 * rootfs_data: each create asked for first */
#define OPENIPC_UR_CREATE_ASKED "setexpr ursize ${filesize} + 0x400000; if ubi check rootfs_data && fwfit free ${ursize}; then ubi create rootfs ${ursize} d; elif fwfit free ${filesize}; then ubi create rootfs ${filesize} d; else echo urwrite: no room beside rootfs_data, dropping it; ubi remove rootfs_data; ubi create rootfs ${filesize} d; fi; setenv ursize; "
#define OPENIPC_UR_FWFIT "fwfit ubifs ${baseaddr} ${filesize} && fwfit rootfs ${filesize}; then " OPENIPC_UR_REMOVE OPENIPC_UR_CREATE_ASKED OPENIPC_UR_DATA "if ubi check rootfs; then " OPENIPC_UR_WRITE "; else echo urwrite: no rootfs volume, nothing written; fi; else echo urwrite: nothing removed or written; fi"
#define OPENIPC_URWRITE \
	"if ubi part ubi; then if " OPENIPC_UR_FWFIT "; else setenv ubifail 1; echo \"urwrite: the ubi partition does not attach (the UBI of other firmware?), nothing removed or written; nand erase.part ubi, then run ur (or loady ${baseaddr}, run urwrite), installs on the blank partition\"; fi"
#define OPENIPC_URWRITE_ATTACH_UNCHECKED \
	"if ubi part ubi && " OPENIPC_UR_FWFIT
#define OPENIPC_URWRITE_UNCHECKED(create) \
	"ubi part ubi; " OPENIPC_UR_REMOVE create OPENIPC_UR_DATA OPENIPC_UR_WRITE
#define OPENIPC_URWRITE_FWFIT(create) \
	"if ubi part ubi && fwfit rootfs ${filesize}; then " OPENIPC_UR_REMOVE create OPENIPC_UR_DATA "if ubi check rootfs; then " OPENIPC_UR_WRITE "; else echo urwrite: no rootfs volume, nothing written; fi; else echo urwrite: ${filesize} bytes do not fit the UBI device, nothing removed or written; fi"

/* ubwrite before fwfit (with the size check, and without it or the
 * partition's name); urwrite before fwfit, before the headroom, and
 * before ubifail; fwrecovery before it looked at ubifail */
#define OPENIPC_RETIRED_MEDIUM \
	"ubwrite=" OPENIPC_NAND_UBWRITE(__stringify(OPENIPC_NAND_BOOT_SIZE), ";", "") "\0" \
	"ubwrite=" OPENIPC_NAND_UBWRITE("0xc0000", ";", "768 KiB ") "\0" \
	"ubwrite=nand erase 0x0 0xc0000; nand write ${baseaddr} 0x0 ${filesize}\0" \
	"urwrite=" OPENIPC_URWRITE_UNCHECKED(OPENIPC_UR_CREATE) "\0" \
	"urwrite=" OPENIPC_URWRITE_UNCHECKED(OPENIPC_UR_CREATE_HEADROOM) "\0" \
	"urwrite=" OPENIPC_URWRITE_FWFIT(OPENIPC_UR_CREATE) "\0" \
	"urwrite=" OPENIPC_URWRITE_ATTACH_UNCHECKED "\0" \
	"fwrecovery=if env exists bootfail; then run fwupd; sleep 5; reset; fi\0"

#define OPENIPC_FWUPD_RESET "setenv ubifail; run fwupd; if env exists ubifail; then setenv ubifail; echo \"*** The ubi partition does not attach: staying at the prompt, a reset would only fetch the image again ***\"; else sleep 5; reset; fi"

#define OPENIPC_LOADKERNEL "ubi part ubi; ubifsmount ubi0:rootfs; ubifsload ${baseaddr} /boot/fitImage || ubifsload ${baseaddr} /boot/uImage"
#define OPENIPC_ENV_MEDIUM \
	"fwupd=run ur\0" \
	OPENIPC_ENV_FILES \
	"ubwrite=" OPENIPC_UBWRITE "\0" \
	"urwrite=" OPENIPC_URWRITE "\0" \
	"loadkernel=" OPENIPC_LOADKERNEL "\0" \
	"mtdids=nand0=" OPENIPC_SFC "\0" \
	"mtds=" OPENIPC_NAND_MTDPARTS "\0" \
	"mtdparts=" OPENIPC_SFC ":" OPENIPC_NAND_MTDPARTS "\0" \
	"bootargs=" OPENIPC_BOOTARGS

#endif /* OPENIPC_MMC, OPENIPC_SPI_NOR, OPENIPC_SPI_NAND */

#ifndef OPENIPC_RETIRED_MEDIUM
#define OPENIPC_RETIRED_MEDIUM ""
#endif
#ifndef OPENIPC_FWUPD_RESET
#define OPENIPC_FWUPD_RESET "run fwupd; sleep 5; reset"
#endif
/* A model without a boot limit: the 2 an earlier build saved goes too.
 * Any other limit someone set stays. */
#if OPENIPC_BOOTLIMIT == 0
#define OPENIPC_RETIRED_BOOTLIMIT "bootlimit=2\0"
#else
#define OPENIPC_RETIRED_BOOTLIMIT ""
#endif

#ifndef OPENIPC_RETIRED_EXTRA
#define OPENIPC_RETIRED_EXTRA ""
#endif
#define OPENIPC_RETIRED_ENV \
	OPENIPC_RETIRED_COMMON OPENIPC_RETIRED_MEDIUM OPENIPC_RETIRED_BOOTLIMIT \
	OPENIPC_RETIRED_EXTRA

/*
 * Boot logo (CONFIG_OPENIPC_BOOTLOGO, which the SoC family's bootlogo
 * command selects), from preboot: the OpenIPC logo drawn by bootlogo. To
 * show a picture instead, load it into RAM and pass its address, e.g.
 *   setenv showlogo 'tftp ${baseaddr} logo.jpg && bootlogo ${baseaddr} || bootlogo'
 * (in a format the family's bootlogo decodes; "bootlogo" alone draws the
 * logo). "setenv showlogo true" turns the logo off; $dispmode picks the
 * mode. The kernel's command line does not change either way.
 */
#ifdef CONFIG_OPENIPC_BOOTLOGO
#define OPENIPC_ENV_LOGO \
	"showlogo=bootlogo\0"
#else
#define OPENIPC_ENV_LOGO ""
#endif

/* OPENIPC_ENV_MEDIUM ends in bootargs, with no NUL: it stays last */
#define OPENIPC_EXTRA_ENV_SETTINGS \
	OPENIPC_ENV_COMMON \
	OPENIPC_ENV_LOGO \
	OPENIPC_ENV_EXTRA \
	OPENIPC_ENV_MEDIUM

/*
 * Mainline's names for these, before and since v2023.01. bootcmd is
 * "run bootflash": a Kconfig symbol where the family's tree has it
 * (shared/openipc/common.config), defined here where it has not.
 */
#define CONFIG_EXTRA_ENV_SETTINGS	OPENIPC_EXTRA_ENV_SETTINGS
#define CFG_EXTRA_ENV_SETTINGS		OPENIPC_EXTRA_ENV_SETTINGS
#define CONFIG_BOOTARGS			OPENIPC_BOOTARGS
#ifndef CONFIG_BOOTCOMMAND
#define CONFIG_BOOTCOMMAND		"run bootflash"
#endif

#endif /* __OPENIPC_COMMON_H */

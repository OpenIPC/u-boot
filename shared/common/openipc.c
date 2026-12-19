// SPDX-License-Identifier: GPL-2.0+
/*
 * OpenIPC's boot layer: SD/USB recovery, the firmware scan and the
 * environment's upkeep, the same on every SoC family.
 *
 * This file is the one copy: it lives in shared/ on the openipc branch and
 * the build lays it over a family's branch. It names no SoC, no family and
 * no driver: the medium (OPENIPC_SPI_NOR, OPENIPC_SPI_NAND, OPENIPC_MMC)
 * and the parameters come from include/configs/openipc-common.h, which the
 * family's config header includes.
 */
#include <version.h>
/* mainline before v2023.01: common.h, and the legacy image header's name */
#if U_BOOT_VERSION_NUM < 2023
#include <common.h>
#define legacy_img_hdr image_header
#endif
#include <config.h>
#include <asm/byteorder.h>
#include <blk.h>
#include <asm/unaligned.h>
#include <command.h>
#include <env.h>
#include <env_internal.h>
#include <search.h>
#include <fs.h>
#include <image.h>
#include <init.h>
#include <malloc.h>
#include <mapmem.h>
#include <memalign.h>
#include <spi.h>
#include <vsprintf.h>
#include <spi_flash.h>
#include <u-boot/crc.h>
#include <linux/ctype.h>
#include <linux/sizes.h>
#ifdef CONFIG_USB
#include <usb.h>
#endif
#ifdef CONFIG_MMC
#include <mmc.h>
#endif
#if !defined(OPENIPC_SPI_NOR) && !defined(OPENIPC_SPI_NAND) && \
    !defined(OPENIPC_MMC)
#error "include configs/openipc-common.h from the board's config header"
#endif
#ifdef CONFIG_ENV_IS_IN_NAND
#include <nand.h>
#endif
#ifdef OPENIPC_SPI_NAND
#include <linux/err.h>
#include <linux/mtd/ubi.h>
#include <ubifs_uboot.h>
#include <mtd.h>
#include <mtd/ubi-user.h>
#include <ubi_uboot.h>
#endif

#define SCAN_FROM (OPENIPC_ENV_OFFSET + CONFIG_ENV_SIZE)
#define SCAN_STEP 0x10000
/* How far to look for the kernel, and for the rootfs past the kernel's end */
#define SCAN_LIMIT 0x400000

#define UBI_MAGIC_ASCII "UBI#"
#define FDT_MAGIC 0xd00dfeed

#define SQSH_SIZE_OFF 0x28	/* bytes_used; 0x58 is the export table */
#define SQSH_MAGIC_BE 0x73717368
#define SQSH_MAGIC_LE 0x68737173

#ifdef OPENIPC_SPI_NAND
#define UBIFS_SB_MAGIC 0x06101831

static int check_ubifs(void *buf) {
  return get_unaligned_le32(buf) == UBIFS_SB_MAGIC;
}

/* Check for the UBI marker without attaching: attaching an empty MTD
 * would create a fresh UBI on flash. UBI writes an EC header to every
 * good eraseblock, so the first good one tells; a corrected read
 * (-EUCLEAN) still holds the data. */
static int ubi_marker_present(void) {
  struct mtd_info *mtd;
  u8 buf[4];
  size_t retlen = 0;
  loff_t off;
  int ret = -ENODEV;

  /* Register the mtdparts partitions before looking one up by name */
  mtd_probe_devices();
  mtd = get_mtd_device_nm("ubi");
  if (IS_ERR(mtd))
    return 0;

  for (off = 0; off < mtd->size; off += mtd->erasesize) {
    if (mtd_block_isbad(mtd, off) > 0)
      continue;
    ret = mtd_read(mtd, off, sizeof(buf), &retlen, buf);
    break;
  }
  put_mtd_device(mtd);

  return (!ret || ret == -EUCLEAN) && retlen == sizeof(buf) &&
         get_unaligned_be32(buf) == UBI_EC_HDR_MAGIC;
}
#endif

/* The kernel image's size from its header (a uImage or a FIT), or 0 when
 * it has none */
static ulong __maybe_unused kernel_image_size(void *buf) {
  if (image_check_magic((struct legacy_img_hdr *)buf))
    return image_get_image_size((struct legacy_img_hdr *)buf);
  if (fdt_magic(buf) == FDT_MAGIC && fdt_check_header(buf) == 0)
    return fdt_totalsize(buf);
  return 0;
}

static int __maybe_unused check_kernel(void *buf) {
  return kernel_image_size(buf) != 0;
}

#ifdef OPENIPC_SPI_NOR

static int check_squashfs(void *buf) {
  uint32_t magic = get_unaligned_be32(buf);

  return magic == SQSH_MAGIC_BE || magic == SQSH_MAGIC_LE;
}

static uint64_t get_squashfs_size(void *buf) {
  uint32_t magic = get_unaligned_be32(buf);
  uint64_t size;

  if (magic == SQSH_MAGIC_BE) {
    size = get_unaligned_be64((u8 *)buf + SQSH_SIZE_OFF);
  } else {
    size = get_unaligned_le64((u8 *)buf + SQSH_SIZE_OFF);
  }

  return size;
}

static int check_rootfs(void *buf, uint64_t *rootfs_size) {
  if (check_squashfs(buf)) {
    *rootfs_size = get_squashfs_size(buf);
    return 1;
  }
  if (memcmp(buf, UBI_MAGIC_ASCII, 4) == 0) {
    *rootfs_size = 0;
    return 1;
  }
  return 0;
}

static struct spi_flash *openipc_flash_probe(void) {
  return spi_flash_probe(CONFIG_SF_DEFAULT_BUS, CONFIG_SF_DEFAULT_CS,
                         CONFIG_SF_DEFAULT_SPEED, CONFIG_SF_DEFAULT_MODE);
}

static int scan_spi_device(struct spi_flash *flash, ulong *kernel_off, ulong *rootfs_off, uint64_t *kernel_size,
                           uint64_t *rootfs_size) {
  u8 *buf;
  ulong offset, limit;
  ulong erase_size = flash->sector_size;
  int ret;

  buf = malloc_cache_aligned(SCAN_STEP);
  if (!buf)
    return -1;

  limit = min_t(ulong, SCAN_FROM + SCAN_LIMIT, flash->size);
  printf("Scanning 0x%x-0x%lx ...\n", SCAN_FROM, limit);

  for (offset = SCAN_FROM; offset < limit; offset += SCAN_STEP) {
    ret = spi_flash_read(flash, offset, SCAN_STEP, buf);
    if (ret != 0)
      continue;

    /* Skip completely empty regions */
    if (buf[0] == 0x00 || buf[0] == 0xFF) {
      int i, uniform = 1;
      for (i = 1; i < 32; i++) {
        if (buf[i] != buf[0]) {
          uniform = 0;
          break;
        }
      }
      if (uniform)
        continue;
    }

    if (!*kernel_off && check_kernel(buf)) {
      ulong end = offset + ALIGN(kernel_image_size(buf), SCAN_STEP);

      *kernel_off = offset;
      printf("Found Kernel at 0x%08lx\n", offset);
      /*
       * The rootfs is past the kernel: skip the image, whose contents could
       * pass for one, and look as far past its end as before it. A large
       * kernel (arm64) ends beyond the first window.
       */
      if (end > offset) {
        limit = min_t(ulong, max_t(ulong, limit, end + SCAN_LIMIT), flash->size);
        offset = end - SCAN_STEP;
        continue;
      }
    }

    if (!*rootfs_off && check_rootfs(buf, rootfs_size)) {
      *rootfs_off = offset;
      printf("Found RootFS at 0x%08lx (%lldk)\n", offset, *rootfs_size / 1024);
    }

    if (*kernel_off && *rootfs_off)
      break;
  }

  if (*kernel_off && *rootfs_off) {
    *kernel_size = *rootfs_off - *kernel_off;
  }

  /* Align rootfs size to erase block boundary */
  if (*rootfs_size > 0) {
    ulong aligned_size = (*rootfs_size + erase_size - 1) & ~(erase_size - 1);
    *rootfs_size = aligned_size;
  }

  free(buf);
  return 0;
}

#endif /* OPENIPC_SPI_NOR */

#ifdef OPENIPC_SPI_NAND
/*
 * The rootfs volume: what is taken for an image, how the volume is sized,
 * and what it costs rootfs_data. The card's recovery does it here
 * (rootfs_install()); urwrite is a script in the environment, which anyone
 * can read and repeat by hand, and asks fwfit the same questions.
 */

/* Room left in the rootfs volume above its image */
#define ROOTFS_HEADROOM SZ_4M

/* UBIFS on-flash format (fs/ubifs/ubifs-media.h) */
#define ROOTFS_UBIFS_CRC_INIT 0xffffffff
#define ROOTFS_UBIFS_CH_SIZE  24
#define ROOTFS_UBIFS_SB_NODE  6
#define ROOTFS_UBIFS_MST_NODE 7

/* A UBIFS node of the given type at img + off, whose CRC holds */
static int rootfs_image_node(const u8 *img, ulong size, ulong off, int type) {
  const u8 *ch = img + off;
  u32 len;

  if (off >= size || size - off < ROOTFS_UBIFS_CH_SIZE)
    return 0;
  len = get_unaligned_le32(ch + 16);
  return check_ubifs((void *)ch) && ch[20] == type &&
         len >= ROOTFS_UBIFS_CH_SIZE && len <= size - off &&
         crc32_le(ROOTFS_UBIFS_CRC_INIT, ch + 8, len - 8) ==
             get_unaligned_le32(ch + 4);
}

/*
 * A whole mkfs.ubifs image made for this UBI device: its superblock and
 * master node check, its LEBs are the device's, and it is as long as the
 * superblock says (mkfs.ubifs writes every LEB in full, so a cut file is
 * shorter). Returns the LEB size, or 0.
 */
static int rootfs_image_check(const u8 *img, ulong size) {
  struct ubi_device_info di;
  u32 leb, cnt;

  if (!rootfs_image_node(img, size, 0, ROOTFS_UBIFS_SB_NODE) ||
      ubi_get_device_info(0, &di))
    return 0;
  leb = get_unaligned_le32(img + 36);
  cnt = get_unaligned_le32(img + 40);
  if (leb != di.leb_size || !cnt || (u64)leb * cnt != size ||
      !rootfs_image_node(img, size, leb, ROOTFS_UBIFS_MST_NODE))
    return 0;
  return leb;
}

/*
 * The rootfs volume holds this image already: the same LEB size, and the
 * image's LEBs at its start with the same data. The volume may be longer:
 * it is made with headroom above its image.
 */
static int rootfs_volume_holds(const u8 *img, ulong size, int leb) {
  struct ubi_volume_desc *desc;
  struct ubi_volume_info vi;
  ulong off;
  char *buf;
  int same;

  desc = ubi_open_volume_nm(0, "rootfs", UBI_READONLY);
  if (IS_ERR(desc))
    return 0;
  ubi_get_volume_info(desc, &vi);
  same = vi.usable_leb_size == leb && (u64)vi.size * leb >= size;
  buf = same ? malloc(leb) : NULL;
  if (!buf)
    same = 0;
  for (off = 0; same && off < size; off += leb)
    same = !ubi_read(desc, off / leb, buf, 0, leb) &&
           !memcmp(buf, img + off, leb);
  free(buf);
  ubi_close_volume(desc);
  return same;
}

static int ubi_volume_exists(const char *name) {
  struct ubi_volume_desc *desc = ubi_open_volume_nm(0, name, UBI_READONLY);

  if (IS_ERR(desc))
    return 0;
  ubi_close_volume(desc);
  return 1;
}

/*
 * `ubi create` and `ubi remove` return a failure as a negative errno. The
 * shell takes that for `exit`: a script stops there, whatever its `if` or
 * `||` says, and run_command() returns 0. So neither is asked: the volume
 * is looked for afterwards, and no script creates one that may not fit.
 */
static int ubi_volume_create(const char *name, ulong size) {
  char cmd[64];

  snprintf(cmd, sizeof(cmd), "ubi create %s 0x%lx d", name, size);
  run_command(cmd, 0);
  return ubi_volume_exists(name) ? 0 : -1;
}

static int ubi_volume_remove(const char *name) {
  char cmd[64];

  if (!ubi_volume_exists(name))
    return 0;
  snprintf(cmd, sizeof(cmd), "ubi remove %s", name);
  run_command(cmd, 0);
  return ubi_volume_exists(name) ? -1 : 0;
}

/*
 * The PEBs a rootfs volume may take: the free ones, and with `all` those
 * of rootfs and rootfs_data, which make room when removed; less what UBI
 * takes back for a short bad-block reserve (ubi_update_reserved()).
 */
static long rootfs_room(struct ubi_device *ubi, bool all) {
  long room = ubi->avail_pebs;
  int i;

  for (i = 0; all && i < ubi->vtbl_slots; i++) {
    struct ubi_volume *vol = ubi->volumes[i];

    if (vol && (!strcmp(vol->name, "rootfs") ||
                !strcmp(vol->name, "rootfs_data")))
      room += vol->reserved_pebs;
  }
  if (ubi->beb_rsvd_level > ubi->beb_rsvd_pebs)
    room -= ubi->beb_rsvd_level - ubi->beb_rsvd_pebs;
  return room;
}

/*
 * Put a UBIFS image in the rootfs volume. Nothing is removed for an image
 * that is not this flash's, that the volume already holds (a card left in
 * must not rewrite the NAND on every boot), or that cannot fit.
 *
 * The volume is made anew: UBI volumes cannot be resized. Beside an
 * existing rootfs_data it is the image plus ROOTFS_HEADROOM, as the
 * firmware's rootfs.ubi and sysupgrade make it, so the next image may grow
 * that much without touching rootfs_data; without room for the headroom,
 * the image alone; if even that does not fit, rootfs_data is dropped. With
 * no rootfs_data yet the volume is the image alone, and the rest is left
 * to the rootfs_data created after it.
 *
 * Returns 1 when it wrote, 0 when the image was there already, -1 else.
 */
static int rootfs_install(const char *who, const u8 *img, ulong size) {
  struct ubi_device *ubi;
  long need, room;
  ulong vsize = size;
  int leb;

  if (ubi_part("ubi", NULL) || !ubi_devices[0]) {
    printf("%s: cannot attach UBI\n", who);
    return -1;
  }
  ubi = ubi_devices[0];

  leb = rootfs_image_check(img, size);
  if (leb <= 0) {
    printf("%s: not a whole UBIFS image for this flash, nothing written\n",
           who);
    return -1;
  }
  if (rootfs_volume_holds(img, size, leb)) {
    printf("%s: the rootfs volume holds this image already\n", who);
    return 0;
  }
  need = DIV_ROUND_UP(size, ubi->leb_size);
  room = rootfs_room(ubi, true);
  if (need > room) {
    printf("%s: %lu bytes need %ld LEBs, the UBI device has %ld for rootfs, "
           "nothing removed or written\n", who, size, need, room);
    return -1;
  }

  if (ubi_volume_remove("rootfs")) {
    printf("%s: cannot remove the rootfs volume\n", who);
    return -1;
  }
  if (ubi_volume_exists("rootfs_data")) {
    room = rootfs_room(ubi, false);
    if (DIV_ROUND_UP(size + ROOTFS_HEADROOM, ubi->leb_size) <= room) {
      vsize = size + ROOTFS_HEADROOM;
    } else if (need > room) {
      printf("%s: no room beside rootfs_data, dropping it\n", who);
      ubi_volume_remove("rootfs_data");
    }
  }
  if (ubi_volume_create("rootfs", vsize)) {
    printf("%s: cannot create the rootfs volume\n", who);
    return -1;
  }
  if (ubi_volume_write("rootfs", (void *)img, size)) {
    printf("%s: failed to write the rootfs volume\n", who);
    return -1;
  }
  /* The data volume takes the remaining space; kept if present */
  if (!ubi_volume_exists("rootfs_data"))
    ubi_volume_create("rootfs_data", 0);

  printf("%s: wrote %lu bytes to the rootfs volume\n", who, size);
  return 1;
}
#endif /* OPENIPC_SPI_NAND */

#if (defined(CONFIG_MMC) || defined(CONFIG_USB_STORAGE)) && defined(CONFIG_FS_FAT)
static const char *recovery_if, *recovery_part;

/* The first partition, else the whole medium (a card formatted without a
 * partition table); the one that worked is remembered for the calls after.
 * The card is mmc OPENIPC_SD_DEV, the stick usb 0. */
static int recovery_mount(const char *ifname) {
  int mmc = !strcmp(ifname, "mmc");
  const char *first = mmc ? __stringify(OPENIPC_SD_DEV) ":1" : "0:1";
  const char *whole = mmc ? __stringify(OPENIPC_SD_DEV) : "0";

  if (recovery_if != ifname) {
    recovery_if = ifname;
    recovery_part = NULL;
  }
  if (recovery_part)
    return fs_set_blk_dev(ifname, recovery_part, FS_TYPE_FAT) ? -1 : 0;
  if (!fs_set_blk_dev(ifname, first, FS_TYPE_FAT)) {
    recovery_part = first;
    return 0;
  }
  if (!fs_set_blk_dev(ifname, whole, FS_TYPE_FAT)) {
    recovery_part = whole;
    return 0;
  }
  return -1;
}

/*
 * Every fs_* call ends in fs_close(), which forgets the device: the next one
 * would read through no filesystem at all ("failed to read" right after
 * fs_exists found the file). So each call selects the medium again.
 */
static int rfs_exists(const char *name) {
  return !recovery_mount(recovery_if) && fs_exists(name);
}

static int rfs_size(const char *name, loff_t *size) {
  return recovery_mount(recovery_if) ? -1 : fs_size(name, size);
}

static int rfs_read(const char *name, ulong addr, loff_t offset, loff_t len,
                    loff_t *actread) {
  return recovery_mount(recovery_if) ? -1 : fs_read(name, addr, offset, len, actread);
}

/* What a file read to CONFIG_SYS_LOAD_ADDR may take: the RAM below the
 * stack and the relocated U-Boot, with room */
static ulong recovery_ram_room(void) {
  return gd->start_addr_sp - SZ_1M - CONFIG_SYS_LOAD_ADDR;
}

#ifdef OPENIPC_SPI_NAND
/* A raw ubifs image from the card, for the rootfs volume. Returns 1 when
 * it was written, 0 with no such file or with it installed already, -1 on
 * a failure. */
static int recovery_write_rootfs(const char *name) {
  loff_t fsize, actread;
  ulong size;
  int ret;

  if (!rfs_exists(name))
    return 0;

  ret = rfs_size(name, &fsize);
  if (ret || fsize == 0) {
    printf("Recovery: failed to stat %s\n", name);
    return -1;
  }
  size = fsize;
  if (size > recovery_ram_room()) {
    printf("Recovery: %s (%lu bytes) does not fit the free RAM\n", name, size);
    return -1;
  }

  ret = rfs_read(name, CONFIG_SYS_LOAD_ADDR, 0, size, &actread);
  if (ret || actread != size) {
    printf("Recovery: failed to read %s\n", name);
    return -1;
  }

  printf("Recovery: %s (%lu bytes)\n", name, size);
  return rootfs_install("Recovery", (const u8 *)CONFIG_SYS_LOAD_ADDR, size);
}
#elif defined(OPENIPC_SPI_NOR)
static struct spi_flash *recovery_flash;

static int recovery_flash_holds(ulong addr, const void *data, ulong len) {
  const ulong chunk = 0x10000;
  u8 *buf = malloc(chunk);
  ulong off, n;
  int same = 1;

  if (!buf)
    return 0;
  for (off = 0; same && off < len; off += n) {
    n = min(len - off, chunk);
    same = !spi_flash_read(recovery_flash, addr + off, n, buf) &&
           !memcmp(buf, (const u8 *)data + off, n);
  }
  free(buf);
  return same;
}

/*
 * One recovery image: a uImage wrapper whose load address is where in the
 * flash its payload goes. Whatever the payload is -- a kernel, a rootfs, a
 * whole firmware, U-Boot itself -- it is written there; the wrapper header
 * never is. Returns 1 when it wrote, 0 when it skipped, -1 on a failed write.
 */
static int recovery_write_img(const char *name, loff_t size) {
  struct legacy_img_hdr hdr;
  loff_t actread;
  ulong addr, len, sect = recovery_flash->sector_size;

  if (size <= (loff_t)sizeof(hdr) ||
      rfs_read(name, (ulong)&hdr, 0, sizeof(hdr), &actread) ||
      actread != sizeof(hdr) || !image_check_magic(&hdr) ||
      !image_check_hcrc(&hdr)) {
    printf("Recovery: %s is not a uImage, skipped\n", name);
    return 0;
  }
  addr = image_get_load(&hdr);
  len = image_get_data_size(&hdr);
  /* a read of length 0 would be a read of the whole file */
  if (!len) {
    printf("Recovery: %s has no data, skipped\n", name);
    return 0;
  }
  /* in 64 bits: a size near 4 GiB would wrap a 32-bit sum */
  if ((loff_t)len > size - (loff_t)sizeof(hdr)) {
    printf("Recovery: %s is shorter than its header says, skipped\n", name);
    return 0;
  }
  if (addr >= recovery_flash->size || len > recovery_flash->size - addr) {
    printf("Recovery: %s (0x%lx + %lu bytes) is outside the flash, skipped\n",
           name, addr, len);
    return 0;
  }
  if (addr % sect) {
    printf("Recovery: %s: 0x%lx is not on a %lu-byte erase boundary, skipped\n",
           name, addr, sect);
    return 0;
  }
  if (len > recovery_ram_room()) {
    printf("Recovery: %s (%lu bytes) does not fit the free RAM, skipped\n",
           name, len);
    return 0;
  }
  if (rfs_read(name, CONFIG_SYS_LOAD_ADDR, sizeof(hdr), len, &actread) ||
      actread != len) {
    printf("Recovery: failed to read %s, skipped\n", name);
    return 0;
  }
  if (crc32(0, (const u8 *)CONFIG_SYS_LOAD_ADDR, len) != image_get_dcrc(&hdr)) {
    printf("Recovery: %s: the data CRC does not match, skipped\n", name);
    return 0;
  }
  /* A card left in the slot: nothing to do, the system boots */
  if (recovery_flash_holds(addr, (void *)CONFIG_SYS_LOAD_ADDR, len)) {
    printf("Recovery: %s is already on the flash at 0x%lx\n", name, addr);
    return 0;
  }

  printf("Recovery: writing %s (%lu bytes) at 0x%lx\n", name, len, addr);
  if (spi_flash_erase(recovery_flash, addr, ALIGN(len, sect)) ||
      spi_flash_write(recovery_flash, addr, len, (void *)CONFIG_SYS_LOAD_ADDR)) {
    printf("Recovery: writing %s failed\n", name);
    return -1;
  }
  printf("Recovery: wrote %s\n", name);
  return 1;
}

struct recovery_file {
  char name[256];
  loff_t size;
};

/* Whether a file is this SoC's: its name carries CONFIG_PRODUCT_SOC as a
 * whole word between '.' or '-' (uImage.ssc337.img, not ssc337de's), so a
 * card holding several cameras' images flashes only this one's. */
static int recovery_name_is_ours(const char *name) {
  const char *soc = CONFIG_PRODUCT_SOC, *p = name;
  size_t n = strlen(soc);

  while ((p = strstr(p, soc))) {
    if ((p == name || p[-1] == '.' || p[-1] == '-') &&
        (p[n] == '.' || p[n] == '-'))
      return 1;
    p++;
  }
  return 0;
}

/* Every *.img of this SoC in the root of the medium, in the order the
 * directory lists them. The names are collected first: reading a file
 * closes the filesystem under an open directory stream. */
static int recovery_images(void) {
  struct recovery_file *files = NULL, *more;
  struct fs_dir_stream *dirs;
  struct fs_dirent *d;
  int n = 0, i, written = 0;
  size_t l;

  if (recovery_mount(recovery_if))
    return 0;
  dirs = fs_opendir("/");
  if (!dirs)
    return 0;
  while ((d = fs_readdir(dirs))) {
    l = strlen(d->name);
    if (d->type != FS_DT_REG || l < 5 || l >= sizeof(files->name) ||
        strcasecmp(d->name + l - 4, ".img"))
      continue;
    if (!recovery_name_is_ours(d->name)) {
      printf("Recovery: %s is not for %s, skipped\n", d->name,
             CONFIG_PRODUCT_SOC);
      continue;
    }
    more = realloc(files, (n + 1) * sizeof(*files));
    if (!more)
      break;
    files = more;
    strcpy(files[n].name, d->name);
    files[n++].size = d->size;
  }
  fs_closedir(dirs);

  for (i = 0; i < n; i++)
    if (recovery_write_img(files[i].name, files[i].size) > 0)
      written++;
  free(files);
  return written;
}
#endif

/* If a script.txt is present on the medium, execute it (uImage script or
 * plain text) instead of searching for kernel/rootfs images. */
static int recovery_run_script(const char *name) {
  loff_t size, actread;
  int ret;
  char cmd[32];

  if (!rfs_exists(name))
    return 0;

  ret = rfs_size(name, &size);
  if (ret || size == 0) {
    printf("Recovery: failed to stat %s\n", name);
    return 1;
  }
  if ((u64)size > recovery_ram_room()) {
    printf("Recovery: %s (%lld bytes) does not fit the free RAM\n", name, size);
    return 1;
  }

  ret = rfs_read(name, CONFIG_SYS_LOAD_ADDR, 0, size, &actread);
  if (ret || actread != size) {
    printf("Recovery: failed to read %s\n", name);
    return 1;
  }

  if (image_check_magic((void *)CONFIG_SYS_LOAD_ADDR)) {
    /* uImage-wrapped script (mkimage -A arm -T script -d ...) */
    sprintf(cmd, "source 0x%lx", (ulong)CONFIG_SYS_LOAD_ADDR);
    ret = run_command(cmd, 0);
  } else {
    /* Plain text script */
    ret = run_command_list((char *)CONFIG_SYS_LOAD_ADDR, size, 0);
  }

  /* The script took recovery over: its result is reported, not retried
   * with the images */
  printf("Recovery: executed %s (%lld bytes)%s\n", name, size,
         ret ? ", it failed" : "");

  return 1;
}

static int recovery_try(void) {
#ifdef OPENIPC_SPI_NAND
  char name[64];
#endif

  /* script.txt takes precedence over the image search */
  if (recovery_run_script("script.txt"))
    return 1;

#ifdef OPENIPC_SPI_NAND
  /* Rootfs. On NAND it carries the kernel (/boot), its volume is sized
   * to the image and rootfs_data takes the rest. */
  sprintf(name, "rootfs.ubifs.%s.img", CONFIG_PRODUCT_SOC);
  return recovery_write_rootfs(name) > 0;
#elif defined(OPENIPC_SPI_NOR)
  return recovery_images() > 0;
#else
  /* eMMC: script.txt only, for now. The card is the firmware itself. */
  return 0;
#endif
}

int firmware_recovery(void) {
  int found = 0;

#ifdef OPENIPC_SPI_NOR
  recovery_flash = openipc_flash_probe();
  if (!recovery_flash)
    return -1;
#endif

#ifdef CONFIG_MMC
	{
		struct mmc *mmc = find_mmc_device(OPENIPC_SD_DEV);

		if (mmc && !mmc_init(mmc) && !recovery_mount("mmc"))
			found |= recovery_try();
	}
#endif

#ifdef CONFIG_USB_STORAGE
	if (!usb_init() && usb_stor_scan(1) == 0 && !recovery_mount("usb"))
		found |= recovery_try();
#endif

  fs_close();
#ifdef OPENIPC_SPI_NOR
  spi_flash_free(recovery_flash);
#endif

  return found ? 0 : -1;
}
#else
int firmware_recovery(void) {
  return -1;
}
#endif

/* What every scan says of firmware it cannot boot: bootfail hands it to
 * fwrecovery. RAM only, like all the scan sets. */
static int firmware_absent(const char *why) {
  printf("Firmware is absent/corrupt (%s)\n", why);
  env_set("bootfail", "1");
  return 0;
}

#ifdef OPENIPC_MMC
/* An MMC device that answers, or NULL */
static struct mmc *openipc_mmc(int dev) {
  struct mmc *mmc = find_mmc_device(dev);

  if (!mmc || mmc_init(mmc))
    return NULL;
  return mmc;
}

/* A file on the card's first partition (FAT) */
static int mmc_sd_has(const char *name) {
  if (fs_set_blk_dev("mmc", __stringify(OPENIPC_SD_DEV) ":1", FS_TYPE_FAT))
    return 0;
  return fs_exists(name);
}

/* The card's firmware: Image and the device tree sdload reads, on its
 * first partition, FAT (the firmware's SD image) */
static int mmc_sd_firmware(void) {
  const char *fdtfile = env_get("fdtfile");

  if (!openipc_mmc(OPENIPC_SD_DEV))
    return 0;
  if (!mmc_sd_has("Image"))
    return 0;
  if (!fdtfile || !mmc_sd_has(fdtfile)) {
    printf("SD card: Image, but no %s\n", fdtfile ? fdtfile : "fdtfile");
    return 0;
  }
  return 1;
}

/* The eMMC kernel partition's first blocks: a uImage header, or a FIT's
 * structure up to its /images node */
#define MMC_KERNEL_PEEK 8192

/*
 * A FIT, not a bare device tree: a node /images under the root. Only the
 * first blocks are read, so the walk keeps to them (libfdt would trust
 * totalsize): the root's properties, then its subnodes and theirs until
 * /images. A FIT's images carry their data, megabytes: mkimage puts
 * /images before /configurations, and the walk ends in its first image.
 */
static int mmc_fit_has_images(const u8 *buf, ulong len) {
  ulong off = fdt_off_dt_struct(buf);
  ulong end = off + fdt_size_dt_struct(buf);
  int depth = 0;

  if (end > len)
    end = len;
  while (off + 4 <= end) {
    u32 tag = get_unaligned_be32(buf + off);
    const char *name;
    ulong n;

    off += 4;
    switch (tag) {
    case FDT_BEGIN_NODE:
      name = (const char *)buf + off;
      n = strnlen(name, end - off);
      if (n == end - off)
        return 0;
      if (depth == 1 && !strcmp(name, FIT_IMAGES_PATH + 1))
        return 1;
      depth++;
      off += ALIGN(n + 1, 4);
      break;
    case FDT_PROP:
      if (off + 8 > end)
        return 0;
      off += 8 + ALIGN(get_unaligned_be32(buf + off), 4);
      break;
    case FDT_END_NODE:
      if (--depth <= 0)
        return 0;
      break;
    case FDT_NOP:
      break;
    default:
      return 0;
    }
  }
  return 0;
}

/*
 * What emmcboot can bootm: a uImage whose header holds (its CRC, a kernel
 * of this architecture), or a FIT with images. A bare device tree, which
 * check_kernel() would take, is neither.
 */
static int mmc_kernel_bootable(const u8 *buf) {
  const struct legacy_img_hdr *hdr = (const void *)buf;

  if (image_check_magic(hdr))
    return image_check_hcrc(hdr) && image_check_arch(hdr, IH_ARCH_DEFAULT) &&
           (image_check_type(hdr, IH_TYPE_KERNEL) ||
            image_check_type(hdr, IH_TYPE_KERNEL_NOLOAD));
  if (fdt_magic(buf) == FDT_MAGIC && !fdt_check_header(buf) &&
      fdt_totalsize(buf) <= OPENIPC_MMC_KERNEL_SIZE)
    return mmc_fit_has_images(buf, MMC_KERNEL_PEEK);
  return 0;
}

/* The eMMC's: a uImage or FIT at the start of its kernel partition */
static int mmc_emmc_firmware(void) {
  struct mmc *mmc = openipc_mmc(OPENIPC_EMMC_DEV);
  ALLOC_CACHE_ALIGN_BUFFER(u8, buf, MMC_KERNEL_PEEK);
  lbaint_t cnt = MMC_KERNEL_PEEK / 512;
  struct blk_desc *desc;

  if (!mmc)
    return 0;
  desc = mmc_get_blk_desc(mmc);
  if (!desc || blk_dread(desc, OPENIPC_MMC_KERNEL_BLK, cnt, buf) != cnt)
    return 0;
  if (mmc_kernel_bootable(buf))
    return 1;
  if (check_kernel(buf))
    printf("eMMC kernel partition: not a bootable uImage or FIT\n");
  return 0;
}

/*
 * The card first, then the eMMC: medium selects ${medium}load and
 * ${medium}boot, rootargs is the root (and the eMMC's partitions) for
 * bootargs. With firmware on both, emmcargs keeps the eMMC's for
 * bootflash to fall back to should the card's not boot. RAM only, like
 * the other media's scan.
 */
static int firmware_scan_mmc(void) {
  const char *parts = env_get("mmcparts");
  char sd[64], emmc[256];
  int on_sd, on_emmc;

  printf("Looking for the firmware on the SD card, then the eMMC...\n");
  snprintf(sd, sizeof(sd), "root=/dev/mmcblk%dp2", OPENIPC_SD_DEV);
  snprintf(emmc, sizeof(emmc), "root=/dev/mmcblk%dp%d%s%s",
           OPENIPC_EMMC_DEV, OPENIPC_MMC_ROOT_PART,
           parts ? " blkdevparts=" : "", parts ? parts : "");
  on_sd = mmc_sd_firmware();
  on_emmc = mmc_emmc_firmware();
  env_set("emmcargs", on_sd && on_emmc ? emmc : NULL);
  if (on_sd) {
    printf("Firmware on the SD card (mmc %d)%s\n", OPENIPC_SD_DEV,
           on_emmc ? ", and on the eMMC" : "");
    env_set("medium", "sd");
    env_set("rootargs", sd);
  } else if (on_emmc) {
    printf("Firmware on the eMMC (mmc %d)\n", OPENIPC_EMMC_DEV);
    env_set("medium", "emmc");
    env_set("rootargs", emmc);
  } else {
    return firmware_absent("no Image and device tree on the SD card, no kernel on the eMMC");
  }
  env_set("bootfail", NULL);
  return 0;
}

/*
 * The environment's area on the eMMC: 0 blank (one byte value all over, as
 * erased or never written), 1 an environment (its CRC holds), -1 anything
 * else or unreadable. A board's own firmware may have its own layout there
 * (ATF or DDR parameters at 0xc0000, on one).
 */
static int mmc_env_area(struct mmc *mmc) {
  struct blk_desc *desc = mmc_get_blk_desc(mmc);
  lbaint_t blk = CONFIG_ENV_OFFSET / 512, cnt = CONFIG_ENV_SIZE / 512;
  env_t *ep;
  u8 *buf;
  ulong i;
  int ret = -1;

  if (!desc)
    return -1;
  buf = malloc_cache_aligned(CONFIG_ENV_SIZE);
  if (!buf)
    return -1;
  if (blk_dread(desc, blk, cnt, buf) == cnt) {
    for (i = 1; i < CONFIG_ENV_SIZE && buf[i] == buf[0]; i++)
      ;
    ep = (env_t *)buf;
    if (i == CONFIG_ENV_SIZE && (buf[0] == 0x00 || buf[0] == 0xff))
      ret = 0;
    else if (crc32(0, ep->data, ENV_SIZE) == ep->crc)
      ret = 1;
  }
  free(buf);
  return ret;
}

/*
 * env/mmc.c asks this for the environment's offset, to load and to save:
 * an area that is neither blank nor an environment is not touched, so
 * saveenv never writes over a board's own firmware. Loading it gives the
 * default environment, as a bad CRC would.
 */
int mmc_get_env_addr(struct mmc *mmc, int copy, u32 *env_addr) {
  if (mmc_env_area(mmc) < 0) {
    printf("eMMC 0x%x: neither blank nor an environment, left alone\n",
           CONFIG_ENV_OFFSET);
    return -1;
  }
  *env_addr = CONFIG_ENV_OFFSET;
  return 0;
}
#endif /* OPENIPC_MMC */

int firmware_scan(void) {
#ifdef OPENIPC_MMC
  return firmware_scan_mmc();
#elif defined(OPENIPC_SPI_NAND)
  u8 buf[64];
  int ret;

  printf("Checking UBI firmware...\n");

  /* Only attach when the UBI actually exists, so we never create one */
  if (!ubi_marker_present()) {
    return firmware_absent("no UBI");
  }

  if (ubi_part("ubi", NULL)) {
    return firmware_absent("cannot attach UBI");
  }

  /* The kernel is a file in the UBIFS rootfs (/boot/fitImage or
   * /boot/uImage): there is no kernel volume to check. */
  ret = ubi_volume_read("rootfs", (char *)buf, sizeof(buf));
  if (ret || !check_ubifs(buf)) {
    return firmware_absent("rootfs volume");
  }

  /* A rootfs without a kernel in it boots nothing: hand it to recovery
   * like a missing one. loadkernel mounts the volume again itself. */
  if (cmd_ubifs_mount("ubi0:rootfs")) {
    return firmware_absent("cannot mount rootfs");
  }
  ret = ubifs_exists("/boot/fitImage") || ubifs_exists("/boot/uImage");
  cmd_ubifs_umount();
  if (!ret) {
    return firmware_absent("no /boot/fitImage or /boot/uImage");
  }

  env_set("bootfail", NULL);

  return 0;
#else
  struct spi_flash *flash;
  ulong kernel_off = 0;
  ulong rootfs_off = 0;
  uint64_t kernel_size = 0;
  uint64_t rootfs_size = 0;

  printf("Automatic flash layout detection...\n");

  flash = openipc_flash_probe();
  if (!flash) {
    printf("Failed to probe SPI flash at %u:%u\n", CONFIG_SF_DEFAULT_BUS, CONFIG_SF_DEFAULT_CS);
    return -1;
  }

  scan_spi_device(flash, &kernel_off, &rootfs_off, &kernel_size, &rootfs_size);

  /* A size the chip cannot hold is a damaged header's: no partition list
   * is made from it, and the firmware counts as broken */
  if (rootfs_off && rootfs_size > flash->size - rootfs_off) {
    printf("RootFS at 0x%08lx: %lldk do not fit the flash\n", rootfs_off, rootfs_size / 1024);
    rootfs_off = 0;
  }

  /*
   * Fixed slots -- the rootfs at the 2 or 3 MiB slot boundary after the
   * kernel, or nothing found to say otherwise -- get the slots' sizes, so the
   * rootfs partition is its whole slot and rootfs_data starts after it. A
   * rootfs packed right after the kernel (a FIT and its squashfs written as
   * one image) keeps the sizes found: a slot there would put the rootfs
   * partition past the squashfs.
   *
   * The 10 MiB rootfs slot is the 3 MiB kernel slot's (the ultimate pair,
   * rootfs at 0x350000; ur moves a large rootfs there before it writes). A
   * rootfs over 5 MiB behind the 2 MiB kernel slot is a packed image that
   * outgrew the lite slot -- an ultimate image on 16 MiB, 7104k at
   * 0x250000 -- and keeps the size found: rounding it up to 10 MiB moved
   * rootfs_data from 0x940000 to 0xc50000, away from the settings there.
   */
  if (!kernel_size || kernel_size == 0x200000 || kernel_size == 0x300000) {
    if (kernel_size <= 0x200000)
      kernel_size = 0x200000;
    if (rootfs_size < 0x500000)
      rootfs_size = 0x500000;
    else if (kernel_size == 0x300000 && rootfs_size < 0xa00000 && flash->size > 0x800000)
      rootfs_size = 0xa00000;
  }

  env_set_hex("fwsize", flash->size - (kernel_off ? kernel_off : env_get_hex("kernaddr", OPENIPC_KERNADDR)));
  spi_flash_free(flash);

  if (kernel_off) {
    char str[32];
    sprintf(str, "0x%08lx", kernel_off);
    env_set("kernaddr", str);

    sprintf(str, "0x%llx", kernel_size);
    env_set("kernsize", str);
  }

  if (rootfs_off) {
    char str[32];
    sprintf(str, "0x%08lx", rootfs_off);
    env_set("rootaddr", str);

    sprintf(str, "0x%llx", rootfs_size);
    env_set("rootsize", str);

    char mtds[128], mtdparts[160];
    const char *mtdids = env_get("mtdids");
    /*
     * An environment saved by an earlier OpenIPC U-Boot has no mtdids: its
     * bootargs carried "mtdparts=${mtdparts}" with the controller name
     * spelled out. Without one the kernel gets "mtdparts=:...", matches no
     * flash, and cannot mount /dev/mtdblock3. Name the controller this
     * build drives, as its own default environment does. The same for a
     * name an earlier U-Boot saved that the kernel no longer knows
     * (OPENIPC_STALE_MTDIDS): only that exact value is replaced.
     */
#ifdef OPENIPC_STALE_MTDIDS
    if (mtdids && !strcmp(mtdids, OPENIPC_STALE_MTDIDS))
      mtdids = NULL;
#endif
    if (!mtdids || !*mtdids) {
      mtdids = OPENIPC_SFC;
      env_set("mtdids", mtdids);
    }
    sprintf(mtds, "%dk(boot),%dk(env),%lldk(kernel),%lldk(rootfs),%lldk@0x%lx(firmware),-(rootfs_data)",
            OPENIPC_ENV_OFFSET / 1024, CONFIG_ENV_SIZE / 1024, kernel_size / 1024, rootfs_size / 1024,
            (kernel_size + rootfs_size) / 1024, kernel_off);
    env_set("mtds", mtds);
    sprintf(mtdparts, "%s:%s", mtdids ? mtdids : "", mtds);
    env_set("mtdparts", mtdparts);
  }

  if (!kernel_off || !rootfs_off) {
    char why[48];

    snprintf(why, sizeof(why), "kernel=0x%lx, rootfs=0x%lx", kernel_off, rootfs_off);
    return firmware_absent(why);
  }
  env_set("bootfail", NULL);

  return 0;
#endif
}

#ifndef OPENIPC_RAM_MAX_SIZE
#ifdef PHYS_SDRAM_1_SIZE
#define OPENIPC_RAM_MAX_SIZE PHYS_SDRAM_1_SIZE
#endif
#endif

#if defined(OPENIPC_RAM_MAX_SIZE) && defined(CONFIG_SYS_SDRAM_BASE)
ulong openipc_ram_size(void)
{
  return get_ram_size((long *)CONFIG_SYS_SDRAM_BASE, OPENIPC_RAM_MAX_SIZE);
}
#endif

/* Check whether the device environment area is still blank (donor-style
 * CRC check): only then it is safe to write the default environment. */
int openipc_env_is_blank(void) {
  u32 crc;

#if defined(CONFIG_ENV_IS_IN_SPI_FLASH)
  struct spi_flash *flash;
  u8 *buf;

  flash = openipc_flash_probe();
  if (!flash)
    return 0;

  /* Cache-aligned: the DMA path invalidates cache lines around the
   * buffer and a plain malloc buffer can share lines with heap metadata */
  buf = malloc_cache_aligned(CONFIG_ENV_SIZE);
  if (!buf) {
    spi_flash_free(flash);
    return 0;
  }

  if (spi_flash_read(flash, CONFIG_ENV_OFFSET, CONFIG_ENV_SIZE, buf)) {
    free(buf);
    spi_flash_free(flash);
    return 0;
  }

  memcpy(&crc, buf, sizeof(crc));
  free(buf);
  spi_flash_free(flash);
#elif defined(CONFIG_ENV_IS_IN_NAND)
  struct mtd_info *mtd = get_nand_dev_by_index(0);
  size_t len = sizeof(crc);

  if (!mtd)
    return 0;

  if (nand_read_skip_bad(mtd, CONFIG_ENV_OFFSET, &len, NULL, mtd->size,
                         (u_char *)&crc))
    return 0;

  if (len != sizeof(crc))
    return 0;
#elif defined(OPENIPC_MMC)
  {
    struct mmc *mmc = find_mmc_device(mmc_get_env_dev());

    return mmc && !mmc_init(mmc) && mmc_env_area(mmc) == 0;
  }
#else
  return 0;
#endif

  return crc == 0xffffffff;
}

/* name's value in the linear "name=value\0...\0" list env, or NULL */
static const char *linear_env_get(const char *env, const char *name) {
  size_t len = strlen(name);

  for (; *env; env += strlen(env) + 1)
    if (!strncmp(env, name, len) && env[len] == '=')
      return env + len + 1;
  return NULL;
}

/* Saved commands that an earlier build shipped and this one replaced
 * (OPENIPC_RETIRED_ENV): exactly those take today's default, once; a command
 * anyone edited is left alone. The list may hold a name more than once, a
 * value per earlier build. */
static void retired_env_migrate(void) {
  static const char retired[] = OPENIPC_RETIRED_ENV "\0";
  const char *r;
  int changed = 0;

  for (r = retired; *r; r += strlen(r) + 1) {
    const char *eq = strchr(r, '=');
    const char *saved, *def;
    char name[32];

    if (!eq || eq - r >= sizeof(name))
      continue;
    memcpy(name, r, eq - r);
    name[eq - r] = '\0';
    saved = env_get(name);
    def = linear_env_get(default_environment, name);
    if (!saved || !def || strcmp(saved, eq + 1) || !strcmp(saved, def))
      continue;
    printf("%s: retired command replaced with the current default\n", name);
    env_set(name, def);
    changed = 1;
  }
  if (changed)
    env_save();
}

/*
 * machex: ethaddr without its colons, in lower case, for a file name on a
 * server (altbootcmd's recovery-${machex}.scr). Set at every boot, in RAM,
 * from the address the environment or the board has by now; with none --
 * one the Ethernet driver makes up later is another at every boot -- there
 * is no machex, and no file of this camera's own to ask for.
 */
static void machex_set(void) {
  const char *mac = env_get("ethaddr");
  char hex[13];
  int n = 0;

  for (; mac && *mac && n < 12; mac++)
    if (isxdigit(*mac))
      hex[n++] = tolower(*mac);
  hex[n] = '\0';
  env_set("machex", n == 12 ? hex : NULL);
}

static int env_keep(const char *name, size_t len) {
  const char *k = OPENIPC_ENV_KEEP;

  while (*k) {
    size_t n = strcspn(k, " ");

    if (n && k[n - 1] == '*' ? len >= n - 1 && !strncmp(name, k, n - 1)
                             : n == len && !strncmp(name, k, n))
      return 1;
    k += n;
    k += strspn(k, " ");
  }
  return 0;
}

static void env_restore(void) {
  const char *r = env_get("restore");
  char *all = NULL, *e;

  if (!r || strcmp(r, "1"))
    return;
  if (hexport_r(&env_htab, '\0', 0, &all, 0, 0, NULL) < 0) {
    puts("restore: cannot read the environment, left as it is\n");
    return;
  }
  puts("restore: resetting the environment to this U-Boot's defaults\n");
  env_set_default(NULL, 0);
  for (e = all; *e; e += strlen(e) + 1) {
    char *eq = strchr(e, '=');

    if (!eq || !env_keep(e, eq - e))
      continue;
    *eq = '\0';
    if (env_set(e, eq + 1))
      printf("restore: could not keep %s\n", e);
    else
      printf("restore: kept %s\n", e);
    *eq = '=';
  }
  free(all);
  if (env_save()) {
    puts("restore: saving failed, booting with the defaults this once\n");
    return;
  }
  puts("restore: saved, resetting\n");
  do_reset(NULL, 0, 0, NULL);
}

int openipc_helper(void) {
  char msize[16];
  env_restore();
  sprintf(msize, "%luM", (ulong)(gd->ram_size / 1024 / 1024));
  env_set("totalmem", msize);
  machex_set();

#ifdef CONFIG_OPENIPC_BOOTLOGO
  /* An environment saved by an earlier U-Boot has neither, and a saved
   * environment is not merged with the new defaults: give it the logo
   * too, without saving, before a recovery script.txt can run them.
   * "setenv showlogo true" turns the logo off. */
  if (!env_get("showlogo"))
    env_set("showlogo", "bootlogo");
  if (!env_get("preboot"))
    env_set("preboot", "run showlogo");
#endif

  /* A saved environment's retired commands are replaced first: a
   * script.txt that runs them would otherwise get the old ones */
  retired_env_migrate();

  /* Recovery checks what it runs: a board may already have set verify=n
   * (so that the split scan below can clear it), and source would then run
   * a wrapped script.txt without its data CRC. Drop it for recovery only
   * and put it back for the boot. */
  {
    const char *v = env_get("verify");
    char *saved = v ? strdup(v) : NULL;

    env_set("verify", NULL);
    firmware_recovery();
    env_set("verify", saved);
    free(saved);
  }

  /* Persist the default environment on first start (or after a bad env);
   * only if the device env area is still blank so we never overwrite
   * foreign data (e.g. a RAM-booted U-Boot on another device). Both saves
   * come before the scan: what it sets (the layout's addresses and
   * mtdparts, a split boot's bootargs without root= and mtdparts=) is for
   * this boot only, and a later fixed-slot image needs the defaults. */
  if ((gd->flags & GD_FLG_ENV_DEFAULT) && openipc_env_is_blank())
    env_save();

  firmware_scan();

  return 0;
}

#ifdef CONFIG_CMD_TFTPBOOT
#include <net.h>
/*
 * tftp: tftpboot's short name. With tftpput built, "tftp" is no longer an
 * abbreviation of one command, and what everyone types would stop working.
 * It is here and not beside tftpboot in cmd/net.c, so that it is the same
 * on every family: a family's tree must not define it too.
 */
U_BOOT_CMD(tftp, 3, 1, do_tftpb,
           "alias for tftpboot",
           "[loadAddress] [[hostIPaddr:]bootfilename]");
#endif

#if defined(OPENIPC_SPI_NAND) && defined(CONFIG_CMD_UBI)
/*
 * fwfit: will an image of <size> bytes fit where ubwrite or urwrite puts
 * it? Asked before anything is erased or removed, so that an image too big
 * leaves the old one, and the user's data, in place.
 *
 *   fwfit boot <size>    the good eraseblocks of the 'boot' partition:
 *                        nand write skips bad blocks, so the nominal size
 *                        overstates the room; a block whose state cannot be
 *                        read fails the check
 *   fwfit rootfs <size>  the attached UBI device ('ubi part' first): its
 *                        free PEBs and those of the rootfs and rootfs_data
 *                        volumes, which may be removed to make room, less
 *                        what UBI takes back for its bad-block reserve
 *   fwfit free <size>    a new volume of <size> bytes fits the attached UBI
 *                        device as it is, nothing removed. Says nothing:
 *                        it is the question urwrite asks before each
 *                        `ubi create`, which must not fail -- `ubi create`
 *                        returns "no space" as a negative errno, the shell
 *                        takes that for `exit`, and the script would stop
 *                        there with the old rootfs already removed
 *   fwfit ubifs <addr> <size>
 *                        the image is a whole UBIFS made for the attached
 *                        UBI device: what recovery takes from a card
 */
static int fwfit_boot(ulong size) {
  struct mtd_info *mtd;
  u64 good = 0;
  loff_t off;

  mtd_probe_devices();
  mtd = get_mtd_device_nm("boot");
  if (IS_ERR(mtd)) {
    printf("fwfit: no boot partition\n");
    return CMD_RET_FAILURE;
  }
  for (off = 0; off < mtd->size; off += mtd->erasesize) {
    int bad = mtd_block_isbad(mtd, off);

    /* a block that cannot be probed would stop the erase half-way */
    if (bad < 0) {
      printf("fwfit: boot block at 0x%llx unreadable: %d\n",
             (unsigned long long)off, bad);
      put_mtd_device(mtd);
      return CMD_RET_FAILURE;
    }
    if (!bad)
      good += mtd->erasesize;
  }
  put_mtd_device(mtd);

  if (size > good) {
    printf("fwfit: %lu bytes do not fit the boot partition's %llu good bytes\n",
           size, good);
    return CMD_RET_FAILURE;
  }
  return CMD_RET_SUCCESS;
}

static int fwfit_rootfs(ulong size) {
  struct ubi_device *ubi = ubi_devices[0];
  long need, room;

  if (!ubi) {
    printf("fwfit: no UBI device attached\n");
    return CMD_RET_FAILURE;
  }
  room = rootfs_room(ubi, true);
  need = DIV_ROUND_UP(size, ubi->leb_size);

  if (need > room) {
    printf("fwfit: %lu bytes need %ld LEBs, the UBI device has %ld for rootfs\n",
           size, need, room);
    return CMD_RET_FAILURE;
  }
  return CMD_RET_SUCCESS;
}

static int fwfit_free(ulong size) {
  struct ubi_device *ubi = ubi_devices[0];

  return ubi && DIV_ROUND_UP(size, ubi->leb_size) <= rootfs_room(ubi, false)
             ? CMD_RET_SUCCESS : CMD_RET_FAILURE;
}

static int fwfit_ubifs(ulong addr, ulong size) {
  const u8 *img = map_sysmem(addr, size);
  int ok = ubi_devices[0] && rootfs_image_check(img, size) > 0;

  unmap_sysmem(img);
  if (!ok)
    printf("fwfit: not a whole UBIFS image for this flash\n");
  return ok ? CMD_RET_SUCCESS : CMD_RET_FAILURE;
}

static int do_fwfit(struct cmd_tbl *cmdtp, int flag, int argc,
                    char *const argv[]) {
  ulong size;

  if (argc < 3 || argc > 4)
    return CMD_RET_USAGE;
  size = hextoul(argv[argc - 1], NULL);
  if (!size) {
    printf("fwfit: empty image\n");
    return CMD_RET_FAILURE;
  }
  if (argc == 4)
    return strcmp(argv[1], "ubifs") ? CMD_RET_USAGE
                                    : fwfit_ubifs(hextoul(argv[2], NULL), size);
  if (!strcmp(argv[1], "boot"))
    return fwfit_boot(size);
  if (!strcmp(argv[1], "rootfs"))
    return fwfit_rootfs(size);
  if (!strcmp(argv[1], "free"))
    return fwfit_free(size);
  return CMD_RET_USAGE;
}

U_BOOT_CMD(fwfit, 4, 0, do_fwfit,
           "check an image before ubwrite/urwrite erase or remove anything",
           "boot <size>   - <size> (hex) fits the boot partition's good blocks\n"
           "fwfit rootfs <size> - <size> (hex) fits the attached UBI device as rootfs,\n"
           "                      with the rootfs and rootfs_data volumes removed\n"
           "fwfit free <size>   - a volume of <size> (hex) fits its free blocks now\n"
           "fwfit ubifs <addr> <size> - a whole UBIFS image made for that device");
#endif /* OPENIPC_SPI_NAND && CONFIG_CMD_UBI */

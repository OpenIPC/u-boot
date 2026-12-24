#include <linux/types.h>
#define MTD_ERASE_DONE		0x08
#define MTD_ERASE_FAILED	0x10
#define MTD_FAIL_ADDR_UNKNOWN	-1LL
struct erase_info {
	u64 addr, len, fail_addr;
	u8 state;
};
struct mtd_info {
	u64 size;
	int (*_read)(struct mtd_info *, loff_t, size_t, size_t *, u_char *);
	int (*_write)(struct mtd_info *, loff_t, size_t, size_t *,
		      const u_char *);
	int (*_erase)(struct mtd_info *, struct erase_info *);
};

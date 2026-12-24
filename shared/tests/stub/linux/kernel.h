#include <stdio.h>
#include <linux/types.h>
#define min_t(t, a, b)	((t)(a) < (t)(b) ? (t)(a) : (t)(b))

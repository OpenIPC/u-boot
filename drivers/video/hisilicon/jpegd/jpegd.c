// SPDX-License-Identifier: GPL-2.0+
/*
 * The hardware JPEG decoder (JPGD) for the boot logo: the vendor's decoder
 * (hi_JpegDecode.c) given the picture's address and length, where the
 * vendor's decjpg command took them from $jpeg_addr, $jpeg_size and $vobuf.
 * The length is found by walking the file to its end-of-image marker, so
 * no size has to be passed, as with the SigmaStar boot logo.
 */
#include <common.h>
#include <cpu_func.h>
#include <asm/cache.h>
#include <hi_disp.h>
#include <linux/kernel.h>
#include "hi_type.h"

/* read by hi_JpegDecode.c */
unsigned char *hilogo;
unsigned long jpeg_size;
unsigned long jpeg_out_size;
int jpeg_too_big;		/* set when the picture exceeds out_size */

extern UINT32 ImgWidth, ImgHeight;
extern int LineBytes;
extern int value_type;
extern UINT32 LoadJpegFile(void *pImg);

/*
 * The length up to and including EOI, or 0 if there is none within max
 * or the frame is not baseline (*why says which).
 */
static ulong jpeg_length(const u8 *p, ulong max, const char **why)
{
	ulong i = 2, len;
	u8 m;

	if (max < 4 || p[0] != 0xff || p[1] != 0xd8)
		return 0;
	/* the marker segments, up to the start of scan */
	for (;;) {
		if (i + 4 > max || p[i] != 0xff)
			return 0;
		if (p[i + 1] == 0xff) {		/* fill byte */
			i++;
			continue;
		}
		len = p[i + 2] << 8 | p[i + 3];
		if (len < 2)
			return 0;
		/* SOF1 to SOF15 (not DHT, JPG or DAC): only SOF0 decodes */
		m = p[i + 1];
		if (m >= 0xc1 && m <= 0xcf && m != 0xc4 && m != 0xc8 &&
		    m != 0xcc) {
			*why = (m & 3) == 2 ?
				"a progressive JPEG; only baseline ones show" :
				"not a baseline JPEG; only baseline ones show";
			return 0;
		}
		if (p[i + 1] == 0xda) {		/* SOS */
			i += 2 + len;
			break;
		}
		i += 2 + len;
	}
	/* the entropy-coded data: 0xff is stuffed, RSTn may occur */
	for (; i + 1 < max; i++) {
		if (p[i] != 0xff || p[i + 1] == 0 || p[i + 1] == 0xff ||
		    (p[i + 1] >= 0xd0 && p[i + 1] <= 0xd7))
			continue;
		return p[i + 1] == 0xd9 ? i + 2 : 0;
	}
	return 0;
}

/* The stream's checks, ahead of the decoder; its length back. */
static ulong jpeg_start(const void *jpeg, ulong max, ulong out_size)
{
	const char *why = "no JPEG there";
	ulong len = jpeg_length(jpeg, max, &why);

	if (!len) {
		printf("jpegd: %s\n", why);
		return 0;
	}
	if ((ulong)jpeg & 0x7f) {
		printf("jpegd: the JPEG must be 128-byte aligned\n");
		return 0;
	}
	hilogo = (unsigned char *)jpeg;
	jpeg_size = len;
	jpeg_out_size = out_size;
	jpeg_too_big = 0;
	return len;
}

int hi_jpegd_info(const void *jpeg, ulong max, int *width, int *height,
		  ulong *need)
{
	/*
	 * LoadJpegFile() with no room parses and checks the headers and
	 * stops at the size check, before the decoder: a JPEG it takes
	 * comes back as "too big", with its size.
	 */
	if (!jpeg_start(jpeg, max, 0) || !LoadJpegFile(NULL) ||
	    !jpeg_too_big)
		return -EINVAL;
	*width = ImgWidth;
	*height = ImgHeight;
	*need = (ulong)ALIGN(ImgWidth, 64) * ALIGN(ImgHeight, 16) * 2;
	return 0;
}

int hi_jpegd_decode(const void *jpeg, ulong max, phys_addr_t out,
		    ulong out_size, int *width, int *height, int *stride)
{
	ulong len = jpeg_start(jpeg, max, out_size);

	if (!len)
		return -EINVAL;
	if (out & 0x7f) {
		printf("jpegd: the output must be 128-byte aligned\n");
		return -EINVAL;
	}
	/* the decoder reads the stream and writes the picture by DMA */
	flush_dcache_range((ulong)jpeg & ~(ARCH_DMA_MINALIGN - 1),
			   ALIGN((ulong)jpeg + len, ARCH_DMA_MINALIGN));
	flush_dcache_range(out, out + out_size);
	invalidate_dcache_range(out, out + out_size);

	/* it parses the headers and refuses a picture larger than out_size */
	if (LoadJpegFile((void *)out)) {
		if (!jpeg_too_big)
			return -EIO;
		printf("jpegd: %ux%u does not fit in %lu bytes\n", ImgWidth,
		       ImgHeight, out_size);
		*width = ImgWidth;
		*height = ImgHeight;
		return -E2BIG;
	}
	invalidate_dcache_range(out, out + out_size);
	/*
	 * A greyscale JPEG (value_type 0) has luma only: the decoder writes
	 * no chroma, and the video layer, which shows 4:2:0, would take
	 * whatever the buffer held. Neutral chroma makes it grey.
	 */
	if (value_type == 0) {
		ulong c = out + (ulong)LineBytes * ALIGN(ImgHeight, 16);
		ulong n = (ulong)LineBytes * ALIGN(ImgHeight, 16) / 2;

		memset((void *)c, 0x80, n);
		flush_dcache_range(c & ~(ARCH_DMA_MINALIGN - 1),
				   ALIGN(c + n, ARCH_DMA_MINALIGN));
	}
	*width = ImgWidth;
	*height = ImgHeight;
	*stride = LineBytes;
	return 0;
}

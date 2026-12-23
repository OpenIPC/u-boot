/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipl.h"
#include "load.h"
#include "regs.h"
#include "sd_host.h"
#include "../../xz/xz_config.h"

#define USB(n)		(REG(0x1425, 0) + ((uint32_t)(n) & ~1u) * 2 + ((n) & 1))
#define FADDR		USB(0x00)
#define INTR_TX		USB(0x02)
#define INTR_RX		USB(0x04)
#define INTR_TXE	USB(0x06)
#define INTR_RXE	USB(0x08)
#define INTR_USB	USB(0x0A)
#define FIFO(ep)	USB(0x20 + (ep) * 4)
#define DMA_MODE	USB(0x86)
#define RX_GATE		USB(0x8A)
#define CSR0		USB(0x102)
#define COUNT0		USB(0x108)
#define TX_MAX		USB(0x110)
#define TX_CSR		USB(0x112)
#define RX_MAX		USB(0x124)
#define RX_CSR		USB(0x126)
#define RX_COUNT	USB(0x128)

#define INTR_RESET	0x04
#define GATE_OPEN	0x4000
#define GATE_SHUT	0x8000
#define GATE_PACKET	0x2000

#define CSR0_RX_READY	0x01
#define CSR0_TX_READY	0x02
#define CSR0_STALLED	0x04
#define CSR0_DATA_END	0x08
#define CSR0_SETUP_END	0x10
#define CSR0_STALL	0x20
#define CSR0_RX_DONE	0x40
#define CSR0_END_DONE	0x80
#define TX_READY	0x01
#define TX_NOT_EMPTY	0x02
#define TX_STALL	0x10
#define TX_RESTART	0x2048
#define TX_TOGGLE	0x40
#define RX_READY	0x01
#define RX_STALL	0x20
#define RX_TOGGLE	0x80

#define EP_IN		1
#define EP_OUT		2
#define EP0_MAX		64
#define BULK_MAX	512
#define STALL_MS	5000
#define QUIET_MS	30000

#define CBW_MAGIC	0x43425355
#define CSW_MAGIC	0x53425355
#define CBW_LEN		31
#define CSW_LEN		13
#define OP_SENSE	0x03
#define OP_INQUIRY	0x12
#define OP_LOADER	0xE8
#define SUB_DATA	1
#define SUB_STATUS	2
#define SUB_LAST	4
#define SUB_DATA2	5
#define NOT_READY	0x023A
#define BAD_REQUEST	0x0524
#define CHUNK_MAX	0x8000
#define INFO_LEN	24
#define IMAGE_MAX	(UBOOT_MAX + 0x1000)
#define STATUS_READY	0x0D
#define STATUS_BAD_SUM	1

#define SCRATCH		((uint8_t *)SD_BUF)
#define IMAGE		((uint8_t *)MMC_BUF)

static const uint8_t descriptors[] = {
	18, 1, 0x00, 0x02, 0, 0, 0, EP0_MAX, 0x20, 0x1B, 0x00, 0x03, 0x00, 0x01, 0, 0, 0, 1,
	10, 6, 0x00, 0x02, 0, 0, 0, EP0_MAX, 1, 0,
	9, 2, 32, 0, 1, 1, 0, 0xC0, 0,
	9, 4, 0, 0, 2, 8, 6, 0x50, 0,
	7, 5, 0x80 | EP_IN, 2, 0x00, 0x02, 0,
	7, 5, EP_OUT, 2, 0x00, 0x02, 0,
};

static const uint8_t inquiry[36] = "\0\200\0\0\037\0\0\0GCREADERUPDATER";

static struct {
	const uint8_t *tx;
	uint32_t tx_left;
	uint8_t reply[2];
	uint8_t config, sending, broken, halted;
	uint16_t sense;
	/* of the image */
	uint8_t info[INFO_LEN];
	uint32_t size, got;
	uint8_t have_info, status, told, last;
} usb;

static void put_le32(uint32_t v, uint8_t *p)
{
	p[0] = v;
	p[1] = v >> 8;
	p[2] = v >> 16;
	p[3] = v >> 24;
}

static void fifo_get(unsigned int ep, uint8_t *to, uint32_t n)
{
	for (; n > 1; n -= 2, to += 2) {
		uint16_t v = r16(FIFO(ep));

		to[0] = v;
		to[1] = v >> 8;
	}
	if (n)
		*to = r8(FIFO(ep));
}

static void fifo_put(unsigned int ep, const uint8_t *from, uint32_t n)
{
	for (; n > 1; n -= 2, from += 2)
		w16(FIFO(ep), from[0] | from[1] << 8);
	if (n)
		w8(FIFO(ep), *from);
}

static void start_over(void)
{
	usb.broken = 1;
	usb.have_info = usb.last = 0;
}

static void gate_open(void)
{
	rmw16(RX_GATE, GATE_SHUT, 0);
	rmw16(RX_GATE, 0, GATE_OPEN);
}

static void pipes_start(void)
{
	w16(RX_MAX, BULK_MAX);
	rmw16(RX_CSR, 0, RX_TOGGLE);
	w8(DMA_MODE, 2);
	w16(RX_GATE, GATE_PACKET);
	rmw8(INTR_RXE, 0, 1 << EP_OUT);
	gate_open();
	w16(TX_MAX, BULK_MAX);
	w16(TX_CSR, TX_RESTART);
	rmw8(INTR_TXE, 0, 1 << EP_IN);
}

static void control_send(void)
{
	uint32_t n = usb.tx_left < EP0_MAX ? usb.tx_left : EP0_MAX;

	fifo_put(0, usb.tx, n);
	usb.tx += n;
	usb.tx_left -= n;
	usb.sending = n == EP0_MAX;
	w8(CSR0, usb.sending ? CSR0_TX_READY : CSR0_TX_READY | CSR0_DATA_END);
}

static const uint8_t *descriptor(uint8_t type, uint8_t index, uint32_t *len)
{
	const uint8_t *d = descriptors;

	if (type != 1 && type != 2 && type != 6)
		return 0;
	for (; d < descriptors + sizeof(descriptors); d += d[0])
		if (d[1] == type && !index--) {
			*len = type == 2 ? d[2] | d[3] << 8 : d[0];
			return d;
		}
	return 0;
}

static int halt_feature(uint8_t ep, int on)
{
	if (ep == (0x80 | EP_IN)) {
		w8(TX_CSR, on ? TX_STALL : TX_TOGGLE);
		if (!on)
			w8(TX_CSR, 0);
	} else if (ep == EP_OUT) {
		w8(RX_CSR, on ? RX_STALL : RX_TOGGLE);
		if (!on)
			w8(RX_CSR, 0);
	} else {
		return -1;
	}
	usb.halted = on;
	return 0;
}

/* 0: no data, 1: usb.tx is the answer, -1: refused */
static int answer(const uint8_t *s)
{
	uint16_t value = s[2] | s[3] << 8;

	usb.tx = usb.reply;
	usb.reply[0] = usb.reply[1] = 0;
	usb.tx_left = 2;
	switch (s[0] << 8 | s[1]) {
	case 0x8000:
		usb.reply[0] = 1;
		return 1;
	case 0x8100:
	case 0x8200:
		if (s[4] == (0x80 | EP_IN))
			usb.reply[0] = !!(r8(TX_CSR) & TX_STALL);
		else if (s[4] == EP_OUT)
			usb.reply[0] = !!(r8(RX_CSR) & RX_STALL);
		return 1;
	case 0x0201:
	case 0x0203:
		return value ? -1 : halt_feature(s[4], s[1] == 3);
	case 0x0005:
		w8(FADDR, value & 0x7F);
		return 0;
	case 0x8006:
		usb.tx = descriptor(value >> 8, value, &usb.tx_left);
		return usb.tx ? 1 : -1;
	case 0x8008:
		usb.reply[0] = usb.config;
		usb.tx_left = 1;
		return 1;
	case 0x0009:
		if (value > 1)
			return -1;
		usb.config = value;
		usb.broken = 1;
		if (value)
			pipes_start();
		return 0;
	case 0x810A:
	case 0xA1FE:
		usb.tx_left = 1;
		return 1;
	case 0x010B:
		pipes_start();
		return 0;
	case 0x21FF:
		start_over();
		return 0;
	}
	return -1;
}

static void control(void)
{
	uint8_t csr = r8(CSR0), s[8];
	uint16_t want;
	int kind;

	if (csr & CSR0_STALLED) {
		usb.sending = 0;
		w8(CSR0, 0);
		return;
	}
	if (csr & CSR0_SETUP_END) {
		usb.sending = 0;
		w8(CSR0, CSR0_END_DONE);
	}
	if (!(csr & CSR0_RX_READY)) {
		if (usb.sending && !(csr & CSR0_TX_READY))
			control_send();
		return;
	}
	usb.sending = 0;
	if (r8(COUNT0) != sizeof(s)) {
		w8(CSR0, CSR0_RX_DONE | CSR0_STALL);
		return;
	}
	fifo_get(0, s, sizeof(s));
	kind = answer(s);
	w8(CSR0, kind < 0 ? CSR0_RX_DONE | CSR0_STALL : CSR0_RX_DONE);
	if (kind > 0) {
		want = s[6] | s[7] << 8;
		if (usb.tx_left > want)
			usb.tx_left = want;
		control_send();
	}
}

static void poll(void)
{
	uint8_t bus = r8(INTR_USB);

	w8(INTR_USB, bus);
	w8(INTR_TX, r8(INTR_TX));
	w8(INTR_RX, r8(INTR_RX));
	if (bus & INTR_RESET) {
		usb.config = 0;
		usb.sending = 0;
		start_over();
		rmw8(DMA_MODE, 0x0F, 0);
		w16(RX_GATE, 0);
	}
	control();
}

static int wait_csr(uint32_t reg, uint8_t mask, uint8_t want, uint32_t ms)
{
	uint32_t start = ticks();

	while ((r8(reg) & mask) != want) {
		poll();
		if (usb.broken || ticks() - start > ms * TICKS_1MS)
			return -1;
	}
	return 0;
}

/* until len bytes or a short packet; the bytes received, or -1 */
static int pipe_get(uint8_t *to, uint32_t len)
{
	uint32_t got = 0, n;

	if (!len)
		return 0;
	do {
		if (got)
			gate_open();
		if (wait_csr(RX_CSR, RX_READY, RX_READY, QUIET_MS))
			return -1;
		n = r16(RX_COUNT);
		if (n > len - got)
			return -1;
		fifo_get(EP_OUT, to + got, n);
		w8(RX_CSR, 0);
		got += n;
	} while (got < len && n == BULK_MAX);
	return got;
}

static int pipe_put(const uint8_t *from, uint32_t len)
{
	uint32_t n;

	for (; len; from += n, len -= n) {
		n = len < BULK_MAX ? len : BULK_MAX;
		if (wait_csr(TX_CSR, TX_READY | TX_NOT_EMPTY, 0, QUIET_MS))
			return -1;
		fifo_put(EP_IN, from, n);
		w8(TX_CSR, TX_READY);
	}
	return wait_csr(TX_CSR, TX_READY, 0, QUIET_MS);
}

static void refuse(uint8_t flags, uint32_t len, uint16_t sense)
{
	int in = flags & 0x80;
	uint32_t reg = in ? TX_CSR : RX_CSR, start;

	usb.sense = sense;
	if (!len)
		return;
	usb.halted = 1;
	rmw8(reg, 0, in ? TX_STALL : RX_STALL);
	start = ticks();
	while (usb.halted && !usb.broken && ticks() - start < STALL_MS * TICKS_1MS)
		poll();
	if (usb.halted)
		w8(reg, 0);
}

static const uint32_t md5_k[64] = {
	0xD76AA478, 0xE8C7B756, 0x242070DB, 0xC1BDCEEE, 0xF57C0FAF,
	0x4787C62A, 0xA8304613, 0xFD469501, 0x698098D8, 0x8B44F7AF,
	0xFFFF5BB1, 0x895CD7BE, 0x6B901122, 0xFD987193, 0xA679438E,
	0x49B40821, 0xF61E2562, 0xC040B340, 0x265E5A51, 0xE9B6C7AA,
	0xD62F105D, 0x02441453, 0xD8A1E681, 0xE7D3FBC8, 0x21E1CDE6,
	0xC33707D6, 0xF4D50D87, 0x455A14ED, 0xA9E3E905, 0xFCEFA3F8,
	0x676F02D9, 0x8D2A4C8A, 0xFFFA3942, 0x8771F681, 0x6D9D6122,
	0xFDE5380C, 0xA4BEEA44, 0x4BDECFA9, 0xF6BB4B60, 0xBEBFBC70,
	0x289B7EC6, 0xEAA127FA, 0xD4EF3085, 0x04881D05, 0xD9D4D039,
	0xE6DB99E5, 0x1FA27CF8, 0xC4AC5665, 0xF4292244, 0x432AFF97,
	0xAB9423A7, 0xFC93A039, 0x655B59C3, 0x8F0CCC92, 0xFFEFF47D,
	0x85845DD1, 0x6FA87E4F, 0xFE2CE6E0, 0xA3014314, 0x4E0811A1,
	0xF7537E82, 0xBD3AF235, 0x2AD7D2BB, 0xEB86D391,
};

static void md5(const uint8_t *p, uint32_t len, uint8_t sum[16])
{
	static const uint8_t turn[4][4] = {
		{ 7, 12, 17, 22 }, { 5, 9, 14, 20 }, { 4, 11, 16, 23 }, { 6, 10, 15, 21 }
	};
	uint32_t s[4] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476 };
	uint32_t end = (len + 8) / 64 * 64 + 64, at, i, g, f, a, b, c, d, n;
	uint8_t tail[64];

	for (at = 0; at < end; at += 64) {
		const uint8_t *block = p + at;

		if (at + 64 > len) {
			n = at < len ? len - at : 0;
			memset(tail, 0, sizeof(tail));
			memcpy(tail, p + at, n);
			if (at <= len)
				tail[n] = 0x80;
			if (at + 64 == end)
				put_le32(len << 3, tail + 56);
			block = tail;
		}
		a = s[0], b = s[1], c = s[2], d = s[3];
		for (i = 0; i < 64; i++) {
			if (i < 16)
				f = (b & c) | (~b & d), g = i;
			else if (i < 32)
				f = (d & b) | (~d & c), g = 5 * i + 1;
			else if (i < 48)
				f = b ^ c ^ d, g = 3 * i + 5;
			else
				f = c ^ (b | ~d), g = 7 * i;
			f += a + md5_k[i] + get_unaligned_le32(block + (g & 15) * 4);
			n = turn[i >> 4][i & 3];
			a = d, d = c, c = b;
			b += f << n | f >> (32 - n);
		}
		s[0] += a, s[1] += b, s[2] += c, s[3] += d;
	}
	for (i = 0; i < 4; i++)
		put_le32(s[i], sum + i * 4);
}

static void judge(void)
{
	uint8_t sum[16];

	md5(IMAGE, usb.size, sum);
	usb.status = usb.got != usb.size || memcmp(sum, usb.info + 8, sizeof(sum));
	usb.last = 1;
	usb.told = 0;
}

/* 0, 1 for data that was taken but is wrong, -1 */
static int take(uint32_t len, int last)
{
	if (!usb.have_info || usb.last) {
		gate_open();
		if (len > CHUNK_MAX || pipe_get(SCRATCH, len) != (int)len)
			return -1;
		if (len != INFO_LEN)
			return 0;
		usb.size = get_unaligned_le32(SCRATCH + 4);
		usb.got = usb.last = 0;
		usb.have_info = usb.size && usb.size <= IMAGE_MAX;
		memcpy(usb.info, SCRATCH, INFO_LEN);
		return !usb.have_info;
	}
	gate_open();
	if (len > usb.size - usb.got || pipe_get(IMAGE + usb.got, len) != (int)len)
		return -1;
	usb.got += len;
	if (last)
		judge();
	return 0;
}

static int loader(const uint8_t *cdb, uint8_t flags, uint32_t len)
{
	uint32_t n = get_unaligned_be32(cdb + 6);
	int bad;

	if (n <= len && cdb[1] == SUB_STATUS && flags & 0x80 && n <= CHUNK_MAX) {
		memset(SCRATCH, 0, n);
		if (usb.last && !usb.told && n >= 4) {
			SCRATCH[0] = STATUS_READY;
			SCRATCH[1] = usb.status ? STATUS_BAD_SUM : 0;
		}
		if (pipe_put(SCRATCH, n))
			return -1;
		usb.told |= usb.last;
		return n;
	}
	if (n <= len && !(flags & 0x80) &&
	    (cdb[1] == SUB_DATA || cdb[1] == SUB_DATA2 || cdb[1] == SUB_LAST)) {
		bad = take(n, cdb[1] == SUB_LAST);
		if (!bad)
			return n;
		usb.sense = BAD_REQUEST;
		usb.have_info = usb.last = 0;
		if (usb.broken || bad > 0)
			return -1;
	}
	refuse(flags, len, BAD_REQUEST);
	return -1;
}

static int send_some(const uint8_t *from, uint32_t n, uint32_t len)
{
	if (n > len)
		n = len;
	return pipe_put(from, n) ? -1 : (int)n;
}

/* one command from the host; -1 when the line is quiet or was reset */
static int serve(void)
{
	uint8_t cbw[32], csw[CSW_LEN], sense[18];
	uint32_t len;
	int done;

	if (pipe_get(cbw, sizeof(cbw)) != CBW_LEN || get_unaligned_le32(cbw) != CBW_MAGIC ||
	    cbw[13])
		return -1;
	len = get_unaligned_le32(cbw + 8);
	switch (cbw[15]) {
	case OP_INQUIRY:
		done = send_some(inquiry, sizeof(inquiry), len);
		break;
	case OP_SENSE:
		memset(sense, 0, sizeof(sense));
		sense[0] = 0x70;
		sense[2] = usb.sense >> 8;
		sense[7] = 10;
		sense[12] = usb.sense;
		done = send_some(sense, sizeof(sense), len);
		break;
	case OP_LOADER:
		done = loader(cbw + 15, cbw[12], len);
		break;
	default:
		refuse(cbw[12], len, cbw[15] < 0xE0 ? NOT_READY : BAD_REQUEST);
		done = -1;
	}
	if (usb.broken)
		return -1;
	put_le32(CSW_MAGIC, csw);
	memcpy(csw + 4, cbw + 4, 4);
	put_le32(len - (done < 0 ? 0 : done), csw + 8);
	csw[12] = done < 0;
	if (pipe_put(csw, sizeof(csw)))
		return -1;
	gate_open();
	return 0;
}

static int receive(void)
{
	uint32_t start = ticks();

	xz_crc32_init();
	memset(&usb, 0, sizeof(usb));
	usb.config = !!r8(FADDR);
	print("waiting for a USB host\r\n");
	do {
		if (!usb.config) {
			usb.broken = 0;
			poll();
			usb.broken = 0;
		} else if (serve()) {
			if (!usb.broken)
				gate_open();
			usb.broken = 0;
		} else {
			start = ticks();
		}
		if (usb.last && usb.told) {
			if (!usb.status)
				return 0;
			print("USB image with a wrong MD5\r\n");
			usb.last = usb.have_info = 0;
		}
	} while (ticks() - start < QUIET_MS * TICKS_1MS);
	return -1;
}

static int find(struct extent *e, int copy)
{
	if (copy > 0)
		return -1;
	e->size = usb.size;
	return 0;
}

static int read(const struct extent *e, uint32_t from, uint32_t to, uint32_t len)
{
	(void)e;
	if (from > usb.size || len > usb.size - from)
		return -1;
	memcpy((void *)to, IMAGE + from, len);
	return 0;
}

const struct store usb_store = {
	.name = "USB",
	.init = receive,
	.find = find,
	.read = read,
};

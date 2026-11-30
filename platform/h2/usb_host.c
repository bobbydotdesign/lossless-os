/*
 * The player as a USB host, for USB-C DACs (dongles).
 *
 * The controller (Synopsys DesignWare OTG, "DWC2") in host mode, polled,
 * in slave mode (we move the data through the FIFOs ourselves, as in
 * device mode). Written from the USB 2.0 specification (chapter 9: the
 * requests and descriptors; chapter 8: transfers) and the controller's
 * standard host register layout (host channels at 0x500, one 0x20 block
 * each). docs/h2-hardware.md, "USB", has the facts.
 *
 * Control transfers go one packet at a time on channel 0: the setup
 * packet, then each data packet with its own toggle, then the status
 * packet. Slow, and simple: control transfers are few.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include "x1000_soc.h"
#include "los_sys.h"
#include "usb_host.h"

#define OTG 0xb3500000u
#define R(off) X1000_REG(OTG + (off))

#define GRSTCTL   0x010
#define GINTSTS   0x014
#define GINTMSK   0x018
#define GRXSTSP   0x020
#define GRXFSIZ   0x024
#define GNPTXFSIZ 0x028
#define GNPTXSTS  0x02c
#define HPTXFSIZ  0x100
#define HCFG      0x400
#define HFIR      0x404
#define HAINTMSK  0x418
#define HPRT0     0x440

#define GRSTCTL_RXFFLSH (1u << 4)
#define GRSTCTL_TXFFLSH (1u << 5)
#define GRSTCTL_TXFNUM(n) ((uint32_t)(n) << 6)
#define GINT_RXFLVL     (1u << 4)

/* Host channel n */
#define HCCHAR(n)   (0x500 + 0x20 * (n))
#define HCINT(n)    (0x508 + 0x20 * (n))
#define HCINTMSK(n) (0x50c + 0x20 * (n))
#define HCTSIZ(n)   (0x510 + 0x20 * (n))
#define FIFO(n)     X1000_REG(OTG + 0x1000u * ((n) + 1))

#define HCCHAR_MPS(n)   ((uint32_t)(n) & 0x7ffu)
#define HCCHAR_EP(n)    ((uint32_t)(n) << 11)
#define HCCHAR_IN       (1u << 15)
#define HCCHAR_LS       (1u << 17)
#define HCCHAR_TYPE(t)  ((uint32_t)(t) << 18)   /* 0 control, 1 isochronous, 2 bulk, 3 interrupt */
#define HCCHAR_MC(n)    ((uint32_t)(n) << 20)
#define HCCHAR_ADDR(a)  ((uint32_t)(a) << 22)
#define HCCHAR_CHDIS    (1u << 30)
#define HCCHAR_CHENA    (1u << 31)

#define HCINT_XFRC  (1u << 0)
#define HCINT_CHH   (1u << 1)
#define HCINT_STALL (1u << 3)
#define HCINT_NAK   (1u << 4)
#define HCINT_ACK   (1u << 5)
#define HCINT_ERRS  ((1u << 2) | (1u << 7) | (1u << 8) | (1u << 9) | (1u << 10))

#define TSIZ_PKTCNT(n) ((uint32_t)(n) << 19)
#define PID_DATA0 0u
#define PID_DATA1 2u
#define PID_SETUP 3u
#define TSIZ_PID(p)    ((uint32_t)(p) << 29)

/* GRXSTSP in host mode: channel 3:0, byte count 14:4, status 20:17 */
#define RX_DATA     2u          /* an IN packet's data */
#define RX_DONE     3u          /* the IN transfer is complete */

/* FIFO memory: 3576 words (docs/h2-hardware.md). Receive, non-periodic
 * transmit (control, bulk), periodic transmit (isochronous audio) */
#define RX_WORDS   1024u
#define NPTX_WORDS 512u
#define PTX_WORDS  1536u

#define CH 0                    /* control transfers' channel */
#define TIMEOUT_MS 500

static uint8_t mps0 = 64;
static uint8_t low_speed;

static void wait_clear(uint32_t off, uint32_t bits)
{
	for (int i = 0; i < 100000 && (R(off) & bits); i++)
		k_busy_wait(1);
}

void usb_host_init(unsigned speed)
{
	R(GRXFSIZ) = RX_WORDS;
	R(GNPTXFSIZ) = (NPTX_WORDS << 16) | RX_WORDS;
	R(HPTXFSIZ) = (PTX_WORDS << 16) | (RX_WORDS + NPTX_WORDS);
	R(GRSTCTL) = GRSTCTL_TXFFLSH | GRSTCTL_TXFNUM(0x10);
	wait_clear(GRSTCTL, GRSTCTL_TXFFLSH);
	R(GRSTCTL) = GRSTCTL_RXFFLSH;
	wait_clear(GRSTCTL, GRSTCTL_RXFFLSH);
	R(HCFG) = 0;                     /* the high-speed PHY's clock */
	R(GINTMSK) = 0;                  /* polled (GINTSTS shows it all); the audio adds SOF */
	R(HAINTMSK) = 0xffffu;
	for (int n = 0; n < 8; n++) {
		R(HCINTMSK(n)) = 0x7ffu;
		R(HCINT(n)) = 0x7ffu;
	}
	R(GINTSTS) = 0xffffffffu;
	low_speed = speed == 2;
	mps0 = speed == 0 ? 64 : 8;
}

/* Stop the channel and wait for it to say it has. An IN channel posts a
 * status as it halts, taken here; an OUT one (the audio, from the
 * interrupt) leaves the receive FIFO alone, as a control transfer may be
 * reading it */
static void halt_ch(int ch, bool in)
{
	uint32_t c = R(HCCHAR(ch));

	if (!(c & HCCHAR_CHENA))
		return;
	R(HCCHAR(ch)) = c | HCCHAR_CHDIS | HCCHAR_CHENA;
	for (int i = 0; i < 2000 && !(R(HCINT(ch)) & HCINT_CHH); i++) {
		while (in && (R(GINTSTS) & GINT_RXFLVL))
			(void)R(GRXSTSP);
		k_busy_wait(5);
	}
	R(HCINT(ch)) = 0x7ffu;
}

static void halt(int ch)
{
	halt_ch(ch, true);
}

static uint32_t chars(uint8_t addr, unsigned ep, bool in, unsigned type, unsigned mps)
{
	return HCCHAR_MPS(mps) | HCCHAR_EP(ep) | (in ? HCCHAR_IN : 0) |
	       (low_speed ? HCCHAR_LS : 0) | HCCHAR_TYPE(type) | HCCHAR_MC(1) | HCCHAR_ADDR(addr);
}

/* One OUT (or SETUP) packet of len bytes; retried on NAK */
static int out_packet(uint8_t addr, unsigned pid, const void *data, unsigned len)
{
	const uint8_t *p = data;
	int64_t until = k_uptime_get() + TIMEOUT_MS;

	for (;;) {
		R(HCINT(CH)) = 0x7ffu;
		R(HCTSIZ(CH)) = len | TSIZ_PKTCNT(1) | TSIZ_PID(pid);
		R(HCCHAR(CH)) = chars(addr, 0, false, 0, mps0) | HCCHAR_CHENA;
		unsigned words = (len + 3) / 4;

		for (int i = 0; i < 1000 && (R(GNPTXSTS) & 0xffffu) < words; i++)
			k_busy_wait(5);
		uint32_t v[16] = {0};          /* up to 64 bytes */

		for (unsigned b = 0; b < len && b < sizeof(v); b++)
			v[b / 4] |= (uint32_t)p[b] << (8 * (b % 4));
		/* the packet in one go: the audio interrupt writes its own between
		 * a SETUP's two words otherwise */
		unsigned key = irq_lock();

		for (unsigned w = 0; w < words; w++)
			FIFO(CH) = v[w];
		irq_unlock(key);
		uint32_t st = 0;

		while (k_uptime_get() < until) {
			st = R(HCINT(CH));
			if (st & (HCINT_XFRC | HCINT_STALL | HCINT_NAK | HCINT_ERRS))
				break;
			k_busy_wait(20);
		}
		if (st & HCINT_XFRC) {
			halt(CH);
			return 0;
		}
		halt(CH);
		if (st & HCINT_STALL)
			return -EPIPE;
		if (k_uptime_get() >= until)
			return -ETIMEDOUT;
		if (!(st & HCINT_NAK))
			return -EIO;
		k_busy_wait(100);              /* NAK: again */
	}
}

/* One IN packet, up to max bytes, into buf; retried on NAK. Bytes read */
static int in_packet(uint8_t addr, unsigned pid, void *buf, unsigned max)
{
	uint8_t *p = buf;
	int64_t until = k_uptime_get() + TIMEOUT_MS;

	for (;;) {
		int got = 0;
		uint32_t st = 0;

		R(HCINT(CH)) = 0x7ffu;
		R(HCTSIZ(CH)) = mps0 | TSIZ_PKTCNT(1) | TSIZ_PID(pid);
		R(HCCHAR(CH)) = chars(addr, 0, true, 0, mps0) | HCCHAR_CHENA;
		while (k_uptime_get() < until) {
			while (R(GINTSTS) & GINT_RXFLVL) {
				uint32_t rx = R(GRXSTSP);
				unsigned n = (rx >> 4) & 0x7ffu;

				if (((rx >> 17) & 0xfu) == RX_DATA && (rx & 0xfu) == CH) {
					for (unsigned w = 0; w < (n + 3) / 4; w++) {
						uint32_t v = FIFO(CH);

						for (unsigned b = 0; b < 4; b++) {
							unsigned at = w * 4 + b;

							if (at < n && (unsigned)got + at < max)
								p[got + at] = (uint8_t)(v >> (8 * b));
						}
					}
					got += n < max - got ? (int)n : (int)(max - got);
				}
			}
			st = R(HCINT(CH));
			if (st & (HCINT_XFRC | HCINT_STALL | HCINT_NAK | HCINT_ERRS))
				break;
			k_busy_wait(20);
		}
		if (st & HCINT_XFRC) {
			halt(CH);
			return got;
		}
		halt(CH);
		if (st & HCINT_STALL)
			return -EPIPE;
		if (k_uptime_get() >= until)
			return -ETIMEDOUT;
		if (!(st & HCINT_NAK))
			return -EIO;
		k_busy_wait(100);
	}
}

static uint32_t ctl_count, ctl_errors;
static int ctl_last_err;

static int control(uint8_t addr, const uint8_t setup[8], void *buf, unsigned len);

int usb_host_control(uint8_t addr, const uint8_t setup[8], void *buf, unsigned len)
{
	int e = control(addr, setup, buf, len);

	ctl_count++;
	if (e < 0) {
		ctl_errors++;
		ctl_last_err = e;
	}
	return e;
}

static int control(uint8_t addr, const uint8_t setup[8], void *buf, unsigned len)
{
	bool in = setup[0] & 0x80;
	unsigned want = setup[6] | setup[7] << 8;
	int e = out_packet(addr, PID_SETUP, setup, 8);

	if (e)
		return e;
	if (want > len)
		want = len;
	unsigned done = 0, pid = PID_DATA1;

	while (done < want) {
		unsigned n = want - done < mps0 ? want - done : mps0;
		int got;

		if (in) {
			got = in_packet(addr, pid, (uint8_t *)buf + done, n);
			if (got < 0)
				return got;
		} else {
			e = out_packet(addr, pid, (uint8_t *)buf + done, n);
			if (e)
				return e;
			got = (int)n;
		}
		done += (unsigned)got;
		pid = pid == PID_DATA1 ? PID_DATA0 : PID_DATA1;
		if (in && (unsigned)got < mps0)
			break;                  /* a short packet ends the data */
	}
	/* status: the other direction, empty, DATA1 */
	if (in) {
		e = out_packet(addr, PID_DATA1, NULL, 0);
	} else {
		uint8_t none[4];

		e = in_packet(addr, PID_DATA1, none, 0);
		e = e < 0 ? e : 0;
	}
	return e ? e : (int)done;
}

static int get_descriptor(uint8_t addr, unsigned type, unsigned index, unsigned lang, void *buf,
			  unsigned len)
{
	const uint8_t setup[8] = {0x80, 6, (uint8_t)index, (uint8_t)type, (uint8_t)lang,
				  (uint8_t)(lang >> 8), (uint8_t)len, (uint8_t)(len >> 8)};

	return usb_host_control(addr, setup, buf, len);
}

/* A string descriptor as plain text (UTF-16 to ASCII, the rest as '?') */
static void get_string(uint8_t addr, unsigned index, unsigned lang, char *out, unsigned n)
{
	uint8_t s[255];

	out[0] = 0;
	if (!index)
		return;
	int got = get_descriptor(addr, 3, index, lang, s, sizeof(s));

	if (got < 2)
		return;
	unsigned len = s[0] < (unsigned)got ? s[0] : (unsigned)got, o = 0;

	for (unsigned i = 2; i + 1 < len && o + 1 < n; i += 2)
		out[o++] = s[i + 1] || s[i] < 0x20 || s[i] > 0x7e ? '?' : (char)s[i];
	out[o] = 0;
}

int usb_host_enumerate(struct usb_host_device *d, int *step)
{
	uint8_t dev[18];
	int e;

	memset(d, 0, sizeof(*d));
	d->speed = low_speed ? 2 : mps0 == 64 ? 0 : 1;
	k_msleep(20);                          /* reset recovery (USB 2.0 §7.1.7.3) */

	*step = 1;                             /* the first 8 bytes: endpoint 0's size */
	e = get_descriptor(0, 1, 0, 0, dev, 8);
	if (e < 8)
		return e < 0 ? e : -EIO;
	mps0 = dev[7] ? dev[7] : 8;
	d->mps0 = mps0;

	*step = 2;                             /* its address */
	const uint8_t set_addr[8] = {0x00, 5, 1, 0, 0, 0, 0, 0};

	e = usb_host_control(0, set_addr, NULL, 0);
	if (e < 0)
		return e;
	k_msleep(5);                           /* SetAddress recovery (§9.2.6.3) */

	*step = 3;                             /* the whole device descriptor */
	e = get_descriptor(1, 1, 0, 0, dev, sizeof(dev));
	if (e < 18)
		return e < 0 ? e : -EIO;
	d->vid = dev[8] | dev[9] << 8;
	d->pid = dev[10] | dev[11] << 8;

	*step = 4;                             /* the configuration: its size, then all of it */
	e = get_descriptor(1, 2, 0, 0, d->config, 9);
	if (e < 9)
		return e < 0 ? e : -EIO;
	unsigned total = d->config[2] | d->config[3] << 8;

	if (total > sizeof(d->config))
		total = sizeof(d->config);
	e = get_descriptor(1, 2, 0, 0, d->config, total);
	if (e < 9)
		return e < 0 ? e : -EIO;
	d->config_len = (unsigned)e;

	/* an audio interface (class 1), and which version: protocol 0x20 is 2.0 */
	for (unsigned i = 0; i + 1 < d->config_len && d->config[i];) {
		const uint8_t *x = d->config + i;

		if (x[1] == 4 && x[0] >= 9 && x[5] == 1)
			d->audio = x[7] == 0x20 ? 2 : 1;
		i += x[0];
	}

	*step = 5;                             /* its names, in the first language it has */
	uint8_t langs[4] = {0};
	unsigned lang = 0x0409;

	if (get_descriptor(1, 3, 0, 0, langs, sizeof(langs)) >= 4)
		lang = langs[2] | langs[3] << 8;
	get_string(1, dev[15], lang, d->product, sizeof(d->product));
	get_string(1, dev[14], lang, d->maker, sizeof(d->maker));
	*step = 6;
	return 0;
}

/* ---- isochronous OUT ----
 *
 * Two channels, one for even microframes and one for odd: while one
 * packet goes out, the next is queued for the microframe after, and only
 * that one (pumped every few tens of microseconds, it's never far off).
 * One that comes too late moves on to the next microframe (a gap the
 * device hears, counted as late). */

#define HFNUM      0x408
#define HPTXSTS    0x410
#define HCCHAR_ODD (1u << 29)
#define HCINT_FRMOR (1u << 9)
#define FRAME_MASK 0x3fffu

static struct {
	uint8_t addr, ep;
	uint16_t mps;
	bool busy[2];
	uint32_t next;            /* the microframe the next packet is for */
	uint32_t sent, late, errors;
	bool open;
} iso;

static uint8_t iso_buf[1024];

void usb_host_iso_open(uint8_t addr, uint8_t ep, uint16_t mps)
{
	memset(&iso, 0, sizeof(iso));
	iso.addr = addr;
	iso.ep = ep & 0xf;
	iso.mps = mps > sizeof(iso_buf) ? sizeof(iso_buf) : mps;
	iso.next = (R(HFNUM) + 2) & FRAME_MASK;
	iso.open = true;
}

static void iso_queue(int ch, uint32_t frame, unsigned (*fill)(uint8_t *, unsigned))
{
	unsigned n = fill(iso_buf, iso.mps), words = (n + 3) / 4;

	R(HCINT(ch)) = 0x7ffu;
	R(HCTSIZ(ch)) = n | TSIZ_PKTCNT(1) | TSIZ_PID(PID_DATA0);
	R(HCCHAR(ch)) = chars(iso.addr, iso.ep, false, 1, iso.mps) | ((frame & 1) ? HCCHAR_ODD : 0) |
			HCCHAR_CHENA;
	for (int i = 0; i < 200 && (R(HPTXSTS) & 0xffffu) < words; i++)
		k_busy_wait(1);
	for (unsigned w = 0; w < words; w++)
		FIFO(ch) = iso_buf[4 * w] | iso_buf[4 * w + 1] << 8 | iso_buf[4 * w + 2] << 16 |
			   (uint32_t)iso_buf[4 * w + 3] << 24;
}

void usb_host_iso_pump(unsigned (*fill)(uint8_t *buf, unsigned max))
{
	if (!iso.open)
		return;
	for (int k = 0; k < 2; k++) {               /* what went out */
		int ch = 1 + k;

		if (!iso.busy[k])
			continue;
		uint32_t st = R(HCINT(ch));

		if (st & HCINT_XFRC) {
			iso.sent++;
		} else if (st & (HCINT_FRMOR | HCINT_ERRS)) {
			iso.errors++;
		} else {
			continue;
		}
		if (R(HCCHAR(ch)) & HCCHAR_CHENA)
			halt_ch(ch, false);
		R(HCINT(ch)) = 0x7ffu;
		iso.busy[k] = false;
	}
	for (int tries = 0; tries < 2; tries++) {   /* what goes next, in order */
		uint32_t now = R(HFNUM) & FRAME_MASK;
		uint32_t ahead = (iso.next - now) & FRAME_MASK;

		if (ahead == 0 || ahead > FRAME_MASK / 2) {
			iso.late++;                     /* missed it: the next microframe */
			iso.next = (now + 1) & FRAME_MASK;
			ahead = 1;
		}
		/* only ever for the very next microframe: a channel set for the
		 * parity of the one in progress is tried in it, too late (a frame
		 * overrun), H2 2026-11-29 */
		if (ahead != 1)
			break;
		int k = (iso.next & 1) ? 1 : 0;        /* odd frames on channel 2, even on 1 */

		if (iso.busy[k])
			break;
		iso_queue(1 + k, iso.next, fill);
		iso.busy[k] = true;
		iso.next = (iso.next + 1) & FRAME_MASK;
	}
}

void usb_host_iso_close(void)
{
	iso.open = false;
	for (int k = 0; k < 2; k++)
		halt_ch(1 + k, false);
}

void usb_host_iso_counts(uint32_t *sent, uint32_t *late, uint32_t *errors)
{
	*sent = iso.sent;
	*late = iso.late;
	*errors = iso.errors;
}

int usb_host_report(char *buf, unsigned n)
{
	return snprintf(buf, n,
			"control: %u, %u failed, last %d\n"
			"audio packets: %u sent, %u late, %u errors; channels busy %u %u\n"
			"channel 1: char %08x int %08x size %08x\nchannel 2: char %08x int %08x size %08x\n"
			"frame %08x, periodic FIFO %08x, port %08x\n",
			ctl_count, ctl_errors, ctl_last_err, iso.sent, iso.late, iso.errors,
			iso.busy[0], iso.busy[1], R(HCCHAR(1)), R(HCINT(1)), R(HCTSIZ(1)),
			R(HCCHAR(2)), R(HCINT(2)), R(HCTSIZ(2)), R(HFNUM), R(HPTXSTS), R(0x440));
}

void usb_host_save(const struct usb_host_device *d, int err, int step)
{
	static char text[4096];
	static const char path[] = "/SD:/.lossless/logs/usb-host.txt";
	int len = snprintf(text, sizeof(text),
			   "result %d at step %d\n%04x:%04x %s speed, endpoint 0 %u bytes, audio class %u\n"
			   "maker: %s\nproduct: %s\nconfiguration (%u bytes):\n",
			   err, step, d->vid, d->pid,
			   d->speed == 0 ? "high" : d->speed == 1 ? "full" : "low", d->mps0, d->audio,
			   d->maker, d->product, d->config_len);

	for (unsigned i = 0; i < d->config_len && d->config[i] && len < (int)sizeof(text) - 64;) {
		const uint8_t *x = d->config + i;

		for (unsigned b = 0; b < x[0] && i + b < d->config_len; b++)
			len += snprintf(text + len, sizeof(text) - len, "%02x ", x[b]);
		text[len - 1] = '\n';
		i += x[0];
	}
	los_mkdir("/SD:/.lossless");
	los_mkdir("/SD:/.lossless/logs");
	los_file_save(path, text, (size_t)len);
}

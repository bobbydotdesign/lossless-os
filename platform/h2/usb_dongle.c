/*
 * A USB-C DAC (dongle) as the player's output: los_usb_audio_* (los_sys.h).
 *
 * The audio thread puts frames in a ring; the USB interrupt, once a
 * microframe (8000 a second), takes rate / 8000 of them (whole frames,
 * the remainder carried: 44.1 kHz is 5 or 6) and sends them as one
 * isochronous packet. The samples go as they are, left-justified in the
 * dongle's sample size (16-bit music to a 24-bit setting gets 8 zero bits
 * below): bit-perfect, the volume in the dongle. A dongle with no volume
 * of its own gets the player's: the samples scaled (exactly as they are
 * at the top step with the EQ off).
 *
 * Setting the dongle up (its format, rate, volume) takes control
 * transfers, which only the USB thread makes: the audio and UI threads ask
 * (a request, or the volume wanted) and the USB thread does it in
 * dongle_service.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include "los_sys.h"
#include "usb_host.h"
#include "usb_uac.h"
#include "usb_dongle.h"
#include "h2_audio.h"

#define ADDR 1                        /* usb_host_enumerate gives it address 1 */

#define RING_FRAMES 65536u            /* 1.5 s at 44.1 kHz, 0.17 s at 384 kHz; a power of 2 */
static int32_t ring[RING_FRAMES * 2];
static volatile uint32_t wpos, rpos;  /* frames, counting up: audio thread / interrupt */

static struct uac_info uac;
static char name[48];
static volatile bool ready;

/* What's playing (set by the USB thread with the interrupt not sending) */
static const struct uac_alt *alt;
static unsigned rate, in_bits, in_ch, shift, acc;
static volatile bool running, paused;
static volatile uint32_t underruns;
static volatile uint64_t taken;       /* frames sent since the start (the interrupt's) */

/* Asked of the USB thread */
enum { REQ_NONE, REQ_START, REQ_STOP };
static K_MUTEX_DEFINE(req_lock);
static K_SEM_DEFINE(req_done, 0, 1);
static volatile int req_kind;
static const struct uac_alt *req_alt;
static unsigned req_rate;
static int req_result;

static volatile int vol_want = -30, vol_set = 1;   /* dB; vol_set 1: nothing set yet */
static volatile bool muted;           /* the player's lowest step: silence sent */
static volatile int trim_want;        /* the EQ's make-up gain, 0.5 dB steps */
static int trim_set;
static int64_t vol_at;
static uint32_t vol_sent;

/* The stream watched: packets stop going out, it starts again (as plugging
 * it in again would). What happened goes to the log as it's pulled out */
static uint32_t wd_sent;
static int64_t wd_since;
static uint32_t restarts;
static char stall_report[512];
static int16_t vol_min, vol_max, vol_res;
static bool vol_ok;
/* A dongle with no volume: ours, a gain on the samples (1 << 30 is 1) */
#define GAIN_ONE (1 << 30)
static volatile int32_t sw_gain = GAIN_ONE;

/* What happened, in order (the last TRAIL of it), for the log */
#define TRAIL 96
static struct ev {
	uint32_t ms;
	char kind;
	int a, b, c;
} trail[TRAIL];
static unsigned trail_n;              /* events since it was plugged in */

static void note(char kind, int a, int b, int c)
{
	unsigned key = irq_lock();
	struct ev *e = &trail[trail_n++ % TRAIL];

	e->ms = k_uptime_get_32();
	e->kind = kind;
	e->a = a;
	e->b = b;
	e->c = c;
	irq_unlock(key);
}

/* ---- the interrupt ---- */

static unsigned fill(uint8_t *buf, unsigned max)
{
	unsigned sub = alt->subslot, frame_bytes = 2 * sub, n = 0;

	acc += rate;
	unsigned frames = acc / 8000;

	acc %= 8000;
	if (frames * frame_bytes > max)
		frames = max / frame_bytes;
	for (unsigned f = 0; f < frames; f++) {
		int32_t l = 0, r = 0;

		if (!paused && rpos != wpos) {
			uint32_t at = (rpos & (RING_FRAMES - 1)) * 2;

			l = ring[at];
			r = ring[at + 1];
			rpos = rpos + 1;
			taken++;
			if (muted)
				l = r = 0;    /* still played through: time goes on */
		} else if (!paused) {
			underruns++;
		}
		uint32_t wl = (uint32_t)l << shift, wr = (uint32_t)r << shift;

		if (sw_gain != GAIN_ONE) {
			wl = (uint32_t)(int32_t)(((int64_t)(int32_t)wl * sw_gain) >> 30);
			wr = (uint32_t)(int32_t)(((int64_t)(int32_t)wr * sw_gain) >> 30);
		}

		for (unsigned b = 0; b < sub; b++)
			buf[n + b] = (uint8_t)(wl >> (8 * b));
		for (unsigned b = 0; b < sub; b++)
			buf[n + sub + b] = (uint8_t)(wr >> (8 * b));
		n += frame_bytes;
	}
	return n;
}

void dongle_isr(void)
{
	if (running)
		usb_host_iso_pump(fill);
}

/* ---- the USB thread ---- */

int dongle_open(const struct usb_host_device *d)
{
	int e = uac_parse(d->config, d->config_len, &uac);

	if (e)
		return e;
	if ((e = uac_set_config(ADDR, d->config[5])))
		return e;
	if ((e = uac_get_rates(ADDR, &uac)))
		return e;
	vol_ok = !uac_volume_range(ADDR, &uac, &vol_min, &vol_max, &vol_res) && vol_max > vol_min;
	vol_set = 1;                     /* set it at the next service */
	/* the dongle's own volume: the samples as they are. Ours: silent
	 * until the next service sets it */
	sw_gain = vol_ok ? GAIN_ONE : 0;
	vol_sent = restarts = 0;
	trail_n = 0;
	note('O', vol_ok ? vol_min : 0, vol_ok ? vol_max : 0, vol_ok ? vol_res : 0);
	strncpy(name, d->product[0] ? d->product : "USB DAC", sizeof(name) - 1);
	name[sizeof(name) - 1] = 0;
	running = paused = false;
	ready = true;
	return 0;
}

static void stream_off(void)
{
	if (!running)
		return;
	running = false;
	k_busy_wait(300);                /* the interrupt done with it */
	usb_host_iso_close();
}

/* The same stream set up again (its interface, rate, channels), the ring
 * and what's queued in it kept */
static void stream_restart(void)
{
	running = false;
	k_busy_wait(300);
	usb_host_iso_close();
	uac_stop(ADDR, &uac);
	int e = uac_start(ADDR, &uac, alt, rate);

	note('R', (int)rate, alt->alt, e);
	if (e)
		return;
	acc = 0;
	usb_host_iso_open(ADDR, alt->ep, alt->mps);
	running = true;
}

static int stream_on(const struct uac_alt *a, unsigned r)
{
	stream_off();
	int e = uac_start(ADDR, &uac, a, r);

	note('S', (int)r, a->alt, e);
	if (e)
		return e;
	alt = a;
	rate = r;
	acc = 0;
	shift = 8u * a->subslot - in_bits;
	wpos = rpos = 0;
	taken = 0;
	underruns = 0;
	paused = false;
	usb_host_iso_open(ADDR, a->ep, a->mps);
	running = true;
	return 0;
}

void dongle_service(void)
{
	int kind = req_kind;

	if (kind != REQ_NONE) {
		req_result = kind == REQ_START ? stream_on(req_alt, req_rate) : 0;
		if (kind == REQ_STOP) {
			note('X', (int)underruns, (int)(taken & 0x7fffffff), 0);
			stream_off();
			uac_stop(ADDR, &uac);
		}
		req_kind = REQ_NONE;
		k_sem_give(&req_done);
	}
	if (running) {                   /* packets still going out? */
		uint32_t sent, late, errs;

		usb_host_iso_counts(&sent, &late, &errs);
		if (sent != wd_sent) {
			wd_sent = sent;
			wd_since = k_uptime_get();
		} else if (k_uptime_get() - wd_since > 50) {
			if (!restarts)
				usb_host_report(stall_report, sizeof(stall_report));
			restarts++;
			stream_restart();
			wd_since = k_uptime_get();
		}
	}
	int want = vol_want, trim = trim_want;

	/* no volume of its own: the player's, on the samples. The jack's
	 * range moved up 2 dB, so the top step is the music as it is */
	if (!vol_ok && (want != vol_set || trim != trim_set)) {
		int lo = -H2_AUDIO_ATT_MIN / 2, hi = -H2_AUDIO_ATT_MAX / 2;
		int db = want < lo ? lo : want > hi ? hi : want;
		float g_db = (float)(db - hi) + trim * 0.5f;

		if (g_db > 0)
			g_db = 0;
		sw_gain = g_db == 0 ? GAIN_ONE : (int32_t)lroundf(GAIN_ONE * powf(10, g_db / 20));
		note('G', want, (int)lroundf(g_db * 256), 0);
		vol_set = want;
		trim_set = trim;
		return;
	}

	/* at most every 150 ms, the latest: a fast turn is a few requests (a
	 * burst of them, 20 in a second, left the Protocol Micro silent until
	 * unplugged, H2 2026-11-29) */
	if (vol_ok && (want != vol_set || trim != trim_set) && k_uptime_get() - vol_at >= 150) {
		vol_at = k_uptime_get();
		vol_sent++;
		/* the player's range (the jack's: -74 to -2 dB) spread over the
		 * dongle's whole range, so every step is heard and the top is
		 * the dongle's loudest; in its own steps, from its lowest */
		int lo = -H2_AUDIO_ATT_MIN / 2, hi = -H2_AUDIO_ATT_MAX / 2;
		int db = want < lo ? lo : want > hi ? hi : want;
		int32_t span = (int32_t)vol_max - vol_min;
		int32_t v = vol_min + span * (db - lo) / (hi - lo);

		int32_t step = vol_res > 0 ? vol_res : 256;

		v += trim * 128;             /* the make-up gain, in real dB (1/256s) */
		if (v > vol_max)
			v = vol_max;
		if (vol_res > 0)
			v = vol_min + (v - vol_min) / vol_res * vol_res;
		/* never its very lowest: dongles can take that as off and stay
		 * silent until the stream starts again (unplugged), H2 2026-11-29 */
		if (v < vol_min + step && vol_min + step <= vol_max)
			v = vol_min + step;
		int e = uac_set_volume(ADDR, &uac, (int16_t)v);

		note('V', want, (int)v, e);
		vol_set = want;
		trim_set = trim;
	}
}

/* What happened, added to /.lossless/logs/usb-dongle.txt (started again
 * once it's big) */
#define LOG_PATH "/SD:/.lossless/logs/usb-dongle.txt"

static void save_log(void)
{
	static char text[1600 + TRAIL * 40];
	int n = snprintf(text, sizeof(text), "\n==== unplugged at %us ====\n",
			 k_uptime_get_32() / 1000);

	n += snprintf(text + n, sizeof(text) - n,
			 "%s\nplaying %u Hz, %u bits in, setting %u (%u bytes, %u bits)\n"
			 "volume requests %u, restarts %u, ring ran dry %u frames\n",
			 name, rate, in_bits, alt ? alt->alt : 0, alt ? alt->subslot : 0,
			 alt ? alt->bits : 0, vol_sent, restarts, underruns);

	n += usb_host_report(text + n, sizeof(text) - n);
	if (restarts && n < (int)sizeof(text) - 32)
		n += snprintf(text + n, sizeof(text) - n, "at the first stop:\n%s", stall_report);
	if (vol_ok)
		n += snprintf(text + n, sizeof(text) - n, "volume range %d to %d, step %d (1/256 dB)\n",
			      vol_min, vol_max, vol_res);
	n += snprintf(text + n, sizeof(text) - n,
		      "what happened (ms: O open min max step, S start rate setting result,\n"
		      "X stop dry played, P pause, V volume dB sent result,\n"
		      "G the player's own volume dB gain(1/256 dB), R restart):\n");
	unsigned first = trail_n > TRAIL ? trail_n - TRAIL : 0;

	for (unsigned k = first; k < trail_n && n < (int)sizeof(text) - 48; k++) {
		const struct ev *e = &trail[k % TRAIL];

		n += snprintf(text + n, sizeof(text) - n, "%u %c %d %d %d\n", e->ms, e->kind, e->a,
			      e->b, e->c);
	}
	los_mkdir("/SD:/.lossless");
	los_mkdir("/SD:/.lossless/logs");
	void *f = los_file_open(LOG_PATH);

	if (f) {
		uint64_t size = los_file_size(f);

		los_file_close(f);
		if (size > 64 * 1024)
			los_file_remove(LOG_PATH);
	}
	los_file_append(LOG_PATH, text, (size_t)n);
}

void dongle_close(void)
{
	ready = false;
	save_log();
	stream_off();
	if (req_kind != REQ_NONE) {
		req_result = -ENODEV;
		req_kind = REQ_NONE;
		k_sem_give(&req_done);
	}
}

void dongle_trim(int half_db)
{
	trim_want = half_db;
}

void dongle_volume(int db)
{
	/* below the jack's quietest: silence, the dongle left as it is (it may
	 * have no mute of its own) */
	muted = db < -H2_AUDIO_ATT_MIN / 2;
	if (muted)
		return;
	vol_want = db;
}

/* ---- the audio thread: los_usb_audio_* ---- */

bool los_usb_audio_ready(void)
{
	return ready;
}

const char *los_usb_audio_name(void)
{
	return name;
}

static bool rate_ok(unsigned r)
{
	if (uac.rate_range)
		return r >= uac.rates[0] && r <= uac.rates[1];
	for (unsigned k = 0; k < uac.nrates; k++)
		if (uac.rates[k] == r)
			return true;
	return false;
}

unsigned los_usb_audio_rate(unsigned r)
{
	if (rate_ok(r))
		return r;
	/* the same family (44.1 or 48 kHz multiples) if it has one, highest
	 * first, up to the music's own; then 48 or 44.1 kHz; then anything */
	unsigned base = r % 11025 == 0 ? 44100 : 48000;

	for (unsigned m = 8; m >= 1; m /= 2)
		if (base * m <= r && rate_ok(base * m))
			return base * m;
	if (rate_ok(48000))
		return 48000;
	if (rate_ok(44100))
		return 44100;
	return uac.rate_range ? uac.rates[1] : uac.nrates ? uac.rates[0] : 48000;
}

static int ask(int kind, const struct uac_alt *a, unsigned r)
{
	k_mutex_lock(&req_lock, K_FOREVER);
	k_sem_reset(&req_done);
	req_alt = a;
	req_rate = r;
	req_kind = kind;
	int e = k_sem_take(&req_done, K_MSEC(2000)) ? -ETIMEDOUT : req_result;

	k_mutex_unlock(&req_lock);
	return e;
}

bool los_usb_audio_start(unsigned r, unsigned bits, unsigned channels)
{
	if (!ready || channels < 1 || channels > 2 || bits < 8 || bits > 32 || !rate_ok(r))
		return false;
	const struct uac_alt *a = uac_pick(&uac, bits, 2);

	if (!a || a->subslot * 8 < bits)
		return false;
	in_bits = bits;
	in_ch = channels;
	return ask(REQ_START, a, r) == 0;
}

size_t los_usb_audio_room(void)
{
	if (!running || paused)
		return 0;
	return RING_FRAMES - 1 - (wpos - rpos);
}

size_t los_usb_audio_write(const int32_t *frames, size_t count)
{
	size_t room = los_usb_audio_room(), n = count < room ? count : room;
	uint32_t w = wpos;

	for (size_t i = 0; i < n; i++, w++) {
		uint32_t at = (w & (RING_FRAMES - 1)) * 2;

		ring[at] = frames[i * in_ch];
		ring[at + 1] = in_ch == 2 ? frames[i * in_ch + 1] : frames[i * in_ch];
	}
	__atomic_store_n(&wpos, w, __ATOMIC_RELEASE);
	return n;
}

uint64_t los_usb_audio_played(void)
{
	unsigned key = irq_lock();
	uint64_t t = taken;

	irq_unlock(key);
	return t;
}

void los_usb_audio_pause(bool p)
{
	if (p != paused)
		note('P', p, 0, 0);
	paused = p;
}

void los_usb_audio_stop(void)
{
	if (ready)
		ask(REQ_STOP, NULL, 0);
}

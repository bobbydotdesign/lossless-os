/*
 * A USB-C DAC (dongle) as the player's output: los_usb_audio_* (los_sys.h).
 *
 * The audio thread puts frames in a ring; the USB interrupt, once a
 * microframe (8000 a second), takes rate / 8000 of them (whole frames,
 * the remainder carried: 44.1 kHz is 5 or 6) and sends them as one
 * isochronous packet. The samples go as they are, left-justified in the
 * dongle's sample size (16-bit music to a 24-bit setting gets 8 zero bits
 * below): bit-perfect, the volume in the dongle.
 *
 * Setting the dongle up (its format, rate, volume) takes control
 * transfers, which only the USB thread makes: the audio and UI threads ask
 * (a request, or the volume wanted) and the USB thread does it in
 * dongle_service.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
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
static int16_t vol_min, vol_max, vol_res;
static bool vol_ok;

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
		} else if (!paused) {
			underruns++;
		}
		uint32_t wl = (uint32_t)l << shift, wr = (uint32_t)r << shift;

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

static int stream_on(const struct uac_alt *a, unsigned r)
{
	stream_off();
	int e = uac_start(ADDR, &uac, a, r);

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
			stream_off();
			uac_stop(ADDR, &uac);
		}
		req_kind = REQ_NONE;
		k_sem_give(&req_done);
	}
	int want = vol_want;

	if (vol_ok && want != vol_set) {
		/* the player's range (the jack's: -74 to -2 dB) spread over the
		 * dongle's whole range, so every step is heard and the top is
		 * the dongle's loudest; in its own steps, from its lowest */
		int lo = -H2_AUDIO_ATT_MIN / 2, hi = -H2_AUDIO_ATT_MAX / 2;
		int db = want < lo ? lo : want > hi ? hi : want;
		int32_t span = (int32_t)vol_max - vol_min;
		int32_t v = vol_min + span * (db - lo) / (hi - lo);

		if (vol_res > 0)
			v = vol_min + (v - vol_min) / vol_res * vol_res;
		uac_set_volume(ADDR, &uac, (int16_t)v);
		vol_set = want;
	}
}

void dongle_close(void)
{
	ready = false;
	stream_off();
	if (req_kind != REQ_NONE) {
		req_result = -ENODEV;
		req_kind = REQ_NONE;
		k_sem_give(&req_done);
	}
}

void dongle_volume(int db)
{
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
	paused = p;
}

void los_usb_audio_stop(void)
{
	if (ready)
		ask(REQ_STOP, NULL, 0);
}

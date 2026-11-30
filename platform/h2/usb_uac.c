/*
 * A USB sound card on the USB-C port: its descriptors read, and the
 * class requests that set its rate, depth and volume.
 *
 * Written from the USB Audio Class specifications: 1.0 (Audio Device
 * Class, and its Frmts and Termt documents) and 2.0 (Audio Devices Rev.
 * 2.0, and Formats 2.0). Any card that follows either; nothing here is
 * about one model.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <string.h>
#include "usb_host.h"
#include "usb_uac.h"

#define DESC_INTERFACE  4
#define DESC_ENDPOINT   5
#define CS_INTERFACE    0x24
#define CLASS_AUDIO     1
#define SUB_CONTROL     1
#define SUB_STREAMING   2

/* Audio control descriptor subtypes */
#define AC_INPUT        0x02
#define AC_FEATURE      0x06
#define AC2_CLOCK_SRC   0x0a
#define AC2_CLOCK_SEL   0x0b
#define AC2_CLOCK_MUL   0x0c
/* Audio streaming descriptor subtypes */
#define AS_GENERAL      0x01
#define AS_FORMAT       0x02

#define TERMINAL_STREAMING 0x0101

#define REQ_CUR   0x01
#define REQ_RANGE 0x02           /* 2.0 */
#define REQ1_MIN  0x82           /* 1.0's GET_MIN, GET_MAX, GET_RES */
#define REQ1_MAX  0x83
#define REQ1_RES  0x84
#define CS_SAM_FREQ 0x01
#define CS_VOLUME   0x02

static const uint32_t common_rates[] = {44100, 48000, 88200, 96000, 176400, 192000,
					352800, 384000};

struct clock_node {
	uint8_t id, kind, src;   /* kind: 0x0a source, 0x0b selector (src: first input), 0x0c multiplier */
};

int uac_parse(const uint8_t *c, unsigned len, struct uac_info *u)
{
	struct clock_node clocks[8];
	unsigned nclocks = 0;
	uint8_t in_term = 0, in_clock = 0;
	int iface = -1, alt = 0, sub = 0;
	struct uac_alt cur = {0};
	bool cur_used = false;

	memset(u, 0, sizeof(*u));
	for (unsigned i = 0; i + 2 <= len && c[i] >= 2 && i + c[i] <= len; i += c[i]) {
		const uint8_t *d = c + i;
		unsigned n = d[0];

		if (d[1] == DESC_INTERFACE && n >= 9) {
			if (cur_used && u->nalts < UAC_MAX_ALTS && cur.ep)
				u->alts[u->nalts++] = cur;
			cur_used = false;
			iface = d[2];
			alt = d[3];
			sub = d[5] == CLASS_AUDIO ? d[6] : 0;
			if (sub == SUB_CONTROL && alt == 0) {
				u->ac_if = d[2];
				u->version = d[7] == 0x20 ? 2 : 1;
			}
			if (sub == SUB_STREAMING && alt > 0) {
				memset(&cur, 0, sizeof(cur));
				cur.alt = (uint8_t)alt;
				cur_used = true;
			}
			continue;
		}
		if (d[1] == CS_INTERFACE && sub == SUB_CONTROL && n >= 4) {
			switch (d[2]) {
			case AC_INPUT:
				if (n >= 8 && (d[4] | d[5] << 8) == TERMINAL_STREAMING && !in_term) {
					in_term = d[3];
					in_clock = u->version == 2 ? d[7] : 0;
				}
				break;
			case AC_FEATURE:
				if (u->version == 2 && n >= 13 && (d[4] == in_term || !u->fu)) {
					u->fu = d[3];
					u->fu_master_vol = ((d[5] >> 2) & 3) == 3;
					u->fu_ch_vol = ((d[9] >> 2) & 3) == 3;
				} else if (u->version == 1 && n >= 7 && (d[4] == in_term || !u->fu)) {
					unsigned size = d[5];

					u->fu = d[3];
					u->fu_master_vol = size && (d[6] & 2);
					u->fu_ch_vol = size && n >= 6 + 2 * size && (d[6 + size] & 2);
				}
				break;
			case AC2_CLOCK_SRC:
			case AC2_CLOCK_SEL:
			case AC2_CLOCK_MUL:
				/* a multiplier's source is d[4]; a selector's d[4] is its
				 * number of inputs, its first input d[5] */
				if (u->version == 2 && nclocks < 8 && n >= 5)
					clocks[nclocks++] = (struct clock_node){
						d[3], d[2],
						d[2] == AC2_CLOCK_SEL && n >= 6 ? d[5] : d[4]};
				break;
			}
			continue;
		}
		if (d[1] == CS_INTERFACE && sub == SUB_STREAMING && cur_used && n >= 4) {
			if (d[2] == AS_GENERAL && u->version == 2 && n >= 11)
				cur.channels = d[10];
			if (d[2] == AS_FORMAT && d[3] == 1) {        /* format type I (PCM) */
				if (u->version == 2 && n >= 6) {
					cur.subslot = d[4];
					cur.bits = d[5];
				} else if (u->version == 1 && n >= 8) {
					cur.channels = d[4];
					cur.subslot = d[5];
					cur.bits = d[6];
					unsigned nf = d[7];

					if (nf == 0 && n >= 14) {           /* continuous */
						u->rates[0] = d[8] | d[9] << 8 | (uint32_t)d[10] << 16;
						u->rates[1] = d[11] | d[12] << 8 | (uint32_t)d[13] << 16;
						u->nrates = 2;
						u->rate_range = true;
					}
					for (unsigned k = 0; k < nf && 8 + 3 * k + 2 < n; k++) {
						uint32_t r = d[8 + 3 * k] | d[9 + 3 * k] << 8 |
							     (uint32_t)d[10 + 3 * k] << 16;
						bool have = false;

						for (unsigned j = 0; j < u->nrates; j++)
							have |= u->rates[j] == r;
						if (!have && u->nrates < UAC_MAX_RATES && !u->rate_range)
							u->rates[u->nrates++] = r;
					}
				}
			}
			continue;
		}
		if (d[1] == DESC_ENDPOINT && n >= 7 && cur_used && (d[3] & 3) == 1) {
			if (!(d[2] & 0x80)) {
				cur.ep = d[2];
				cur.sync = (d[3] >> 2) & 3;
				cur.mps = (d[4] | d[5] << 8) & 0x7ff;
				cur.interval = d[6];
				u->as_if = (uint8_t)iface;
			} else if (((d[3] >> 4) & 3) == 1) {
				cur.fb_ep = d[2];               /* explicit feedback */
			}
		}
	}
	if (cur_used && u->nalts < UAC_MAX_ALTS && cur.ep)
		u->alts[u->nalts++] = cur;

	/* the clock source behind the streaming terminal, through any selector or multiplier */
	uint8_t id = in_clock;

	for (int hop = 0; hop < 8 && id; hop++) {
		unsigned k = 0;

		while (k < nclocks && clocks[k].id != id)
			k++;
		if (k == nclocks)
			break;
		if (clocks[k].kind == AC2_CLOCK_SRC) {
			u->clock = id;
			break;
		}
		id = clocks[k].src;
	}
	if (!u->version || !u->nalts)
		return -ENODEV;
	return 0;
}

static int ctl(uint8_t addr, uint8_t type, uint8_t req, uint16_t value, uint16_t index, void *buf,
	       uint16_t len)
{
	const uint8_t s[8] = {type, req, (uint8_t)value, (uint8_t)(value >> 8), (uint8_t)index,
			      (uint8_t)(index >> 8), (uint8_t)len, (uint8_t)(len >> 8)};

	return usb_host_control(addr, s, buf, len);
}

int uac_set_config(uint8_t addr, uint8_t value)
{
	int e = ctl(addr, 0x00, 9, value, 0, NULL, 0);

	return e < 0 ? e : 0;
}

int uac_get_rates(uint8_t addr, struct uac_info *u)
{
	if (u->version == 1)
		return u->nrates ? 0 : -ENODATA;
	uint8_t b[2 + 12 * 16];
	uint16_t index = (uint16_t)(u->clock << 8 | u->ac_if);
	int e = ctl(addr, 0xa1, REQ_RANGE, CS_SAM_FREQ << 8, index, b, 2);

	if (e < 2)
		return e < 0 ? e : -EIO;
	unsigned n = b[0] | b[1] << 8;

	if (n > 16)
		n = 16;
	e = ctl(addr, 0xa1, REQ_RANGE, CS_SAM_FREQ << 8, index, b, (uint16_t)(2 + 12 * n));
	if (e < 2)
		return e < 0 ? e : -EIO;
	u->nrates = 0;
	for (unsigned k = 0; k < n && 2 + 12 * k + 12 <= (unsigned)e; k++) {
		const uint8_t *r = b + 2 + 12 * k;
		uint32_t lo = r[0] | r[1] << 8 | (uint32_t)r[2] << 16 | (uint32_t)r[3] << 24;
		uint32_t hi = r[4] | r[5] << 8 | (uint32_t)r[6] << 16 | (uint32_t)r[7] << 24;

		for (unsigned j = 0; j < sizeof(common_rates) / sizeof(common_rates[0]); j++) {
			uint32_t rate = common_rates[j];
			bool have = false;

			if (rate < lo || rate > hi || (lo == hi && rate != lo))
				continue;
			for (unsigned m = 0; m < u->nrates; m++)
				have |= u->rates[m] == rate;
			if (!have && u->nrates < UAC_MAX_RATES)
				u->rates[u->nrates++] = rate;
		}
	}
	return u->nrates ? 0 : -ENODATA;
}

static uint8_t vol_channel(const struct uac_info *u)
{
	return u->fu_master_vol ? 0 : 1;
}

int uac_volume_range(uint8_t addr, const struct uac_info *u, int16_t *min, int16_t *max,
		     int16_t *res)
{
	if (!u->fu || (!u->fu_master_vol && !u->fu_ch_vol))
		return -ENOTSUP;
	uint16_t value = CS_VOLUME << 8 | vol_channel(u);
	uint16_t index = (uint16_t)(u->fu << 8 | u->ac_if);

	if (u->version == 2) {
		uint8_t b[8];
		int e = ctl(addr, 0xa1, REQ_RANGE, value, index, b, sizeof(b));

		if (e < 8)
			return e < 0 ? e : -EIO;
		*min = (int16_t)(b[2] | b[3] << 8);
		*max = (int16_t)(b[4] | b[5] << 8);
		*res = (int16_t)(b[6] | b[7] << 8);
		return 0;
	}
	uint8_t b[2];
	int16_t *out[3] = {min, max, res};
	const uint8_t reqs[3] = {REQ1_MIN, REQ1_MAX, REQ1_RES};

	for (int k = 0; k < 3; k++) {
		int e = ctl(addr, 0xa1, reqs[k], value, index, b, 2);

		if (e < 2)
			return e < 0 ? e : -EIO;
		*out[k] = (int16_t)(b[0] | b[1] << 8);
	}
	return 0;
}

int uac_set_volume(uint8_t addr, const struct uac_info *u, int16_t db256)
{
	if (!u->fu || (!u->fu_master_vol && !u->fu_ch_vol))
		return -ENOTSUP;
	uint16_t index = (uint16_t)(u->fu << 8 | u->ac_if);
	uint8_t b[2] = {(uint8_t)db256, (uint8_t)((uint16_t)db256 >> 8)};

	if (u->fu_master_vol)
		return ctl(addr, 0x21, REQ_CUR, CS_VOLUME << 8, index, b, 2) < 0 ? -EIO : 0;
	for (uint8_t ch = 1; ch <= 2; ch++) {
		if (ctl(addr, 0x21, REQ_CUR, (uint16_t)(CS_VOLUME << 8 | ch), index, b, 2) < 0)
			return -EIO;
	}
	return 0;
}

/* The volume it's at now (its first channel, or the master), in 1/256 dB */
int uac_get_volume(uint8_t addr, const struct uac_info *u, int16_t *db256)
{
	if (!u->fu || (!u->fu_master_vol && !u->fu_ch_vol))
		return -ENOTSUP;
	uint8_t b[2];
	int e = ctl(addr, 0xa1, u->version == 2 ? REQ_CUR : 0x81,
		    (uint16_t)(CS_VOLUME << 8 | vol_channel(u)), (uint16_t)(u->fu << 8 | u->ac_if), b, 2);

	if (e < 2)
		return e < 0 ? e : -EIO;
	*db256 = (int16_t)(b[0] | b[1] << 8);
	return 0;
}

int uac_start(uint8_t addr, const struct uac_info *u, const struct uac_alt *a, uint32_t rate)
{
	int e = ctl(addr, 0x01, 11, a->alt, u->as_if, NULL, 0);       /* SET_INTERFACE */

	if (e < 0)
		return e;
	if (u->version == 2) {
		uint8_t b[4] = {(uint8_t)rate, (uint8_t)(rate >> 8), (uint8_t)(rate >> 16),
				(uint8_t)(rate >> 24)};

		e = ctl(addr, 0x21, REQ_CUR, CS_SAM_FREQ << 8, (uint16_t)(u->clock << 8 | u->ac_if),
			b, 4);
	} else {
		uint8_t b[3] = {(uint8_t)rate, (uint8_t)(rate >> 8), (uint8_t)(rate >> 16)};

		e = ctl(addr, 0x22, REQ_CUR, CS_SAM_FREQ << 8, a->ep, b, 3);
	}
	return e < 0 ? e : 0;
}

int uac_stop(uint8_t addr, const struct uac_info *u)
{
	int e = ctl(addr, 0x01, 11, 0, u->as_if, NULL, 0);

	return e < 0 ? e : 0;
}

const struct uac_alt *uac_pick(const struct uac_info *u, unsigned bits, unsigned channels)
{
	const struct uac_alt *best = NULL;

	for (unsigned k = 0; k < u->nalts; k++) {
		const struct uac_alt *a = &u->alts[k];

		if (a->bits < bits || (a->channels && a->channels != channels))
			continue;
		if (!best || a->bits < best->bits)
			best = a;
	}
	return best;
}

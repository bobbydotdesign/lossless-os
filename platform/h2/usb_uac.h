/*
 * A USB sound card (USB Audio Class 1 or 2) on the player's USB-C port:
 * what its descriptors say, and the requests that set it up. usb_uac.c;
 * the transfers are usb_host.c's.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef USB_UAC_H
#define USB_UAC_H

#include <stdbool.h>
#include <stdint.h>

#define UAC_MAX_ALTS  8
#define UAC_MAX_RATES 16

/* One way to send it audio: an alternate setting of its streaming interface */
struct uac_alt {
	uint8_t alt;
	uint8_t subslot;         /* bytes a sample takes */
	uint8_t bits;            /* of which carry sound */
	uint8_t channels;
	uint8_t ep;              /* the OUT endpoint */
	uint8_t sync;            /* 1 asynchronous, 2 adaptive, 3 synchronous */
	uint8_t fb_ep;           /* asynchronous: the feedback endpoint (IN), or 0 */
	uint16_t mps;            /* bytes a packet can carry */
	uint8_t interval;        /* bInterval */
};

struct uac_info {
	uint8_t version;         /* 1 or 2 */
	uint8_t ac_if;           /* audio control interface */
	uint8_t as_if;           /* the streaming interface we play to */
	uint8_t clock;           /* 2.0: the clock source behind it (its ID) */
	uint8_t fu;              /* a feature unit on the way out, or 0 */
	uint8_t fu_master_vol;   /* volume on channel 0 (master) */
	uint8_t fu_ch_vol;       /* volume on channels 1 and 2 */
	uint8_t nalts;
	struct uac_alt alts[UAC_MAX_ALTS];
	uint8_t nrates;          /* 1.0: from the format descriptor; 2.0: from GET RANGE */
	uint32_t rates[UAC_MAX_RATES];
	bool rate_range;         /* 1.0: rates[0] to rates[1], continuous */
};

/* What the configuration descriptor says. 0, or negative: no audio out */
int uac_parse(const uint8_t *config, unsigned len, struct uac_info *u);

/* The requests (to the device at addr). 0, or negative */
int uac_set_config(uint8_t addr, uint8_t value);
int uac_get_rates(uint8_t addr, struct uac_info *u);
int uac_volume_range(uint8_t addr, const struct uac_info *u, int16_t *min, int16_t *max,
		     int16_t *res);
int uac_set_volume(uint8_t addr, const struct uac_info *u, int16_t db256);
int uac_get_volume(uint8_t addr, const struct uac_info *u, int16_t *db256);
int uac_start(uint8_t addr, const struct uac_info *u, const struct uac_alt *a, uint32_t rate);
int uac_stop(uint8_t addr, const struct uac_info *u);

/* The alternate setting for a sample depth (the smallest that holds it), or NULL */
const struct uac_alt *uac_pick(const struct uac_info *u, unsigned bits, unsigned channels);

#endif

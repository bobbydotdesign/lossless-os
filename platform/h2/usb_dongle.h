/*
 * A USB-C DAC (dongle) as the player's output (usb_dongle.c): the
 * los_usb_audio_* calls of los_sys.h, on top of usb_host.c and usb_uac.c.
 * h2_usb.c finds the dongle, powers it and runs these on the USB thread
 * and in the USB interrupt.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef USB_DONGLE_H
#define USB_DONGLE_H

#include <stdbool.h>
#include "usb_host.h"

/* USB thread: the device just enumerated. 0 if it's a sound card we can
 * play to (configured, its rates and volume read), negative if not */
int dongle_open(const struct usb_host_device *d);
/* USB thread, every few milliseconds while it's there: start, stop and
 * volume, as asked for by the audio and UI threads */
void dongle_service(void);
/* USB thread: it's gone (or going): no more audio, nothing waits */
void dongle_close(void);

/* The USB interrupt, every microframe: the next packet */
void dongle_isr(void);

/* Volume, in dB (from h2_audio.c's los_volume_set): any thread */
void dongle_volume(int db);
/* Make-up gain on top, in 0.5 dB steps (the EQ's, from los_volume_trim):
 * any thread */
void dongle_trim(int half_db);

#endif

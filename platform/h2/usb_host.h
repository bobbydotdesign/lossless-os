/*
 * The player as a USB host (usb_host.c): for USB-C DACs (dongles). The
 * controller is put in host mode by h2_usb.c once the port is powered;
 * this file talks to the device on it.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef USB_HOST_H
#define USB_HOST_H

#include <stdbool.h>
#include <stdint.h>

/* What the device on the port said it is */
struct usb_host_device {
	uint16_t vid, pid;
	uint8_t speed;                /* 0 high, 1 full, 2 low (HPRT0's speed field) */
	uint8_t mps0;                 /* endpoint 0's packet size */
	uint8_t audio;                /* 0 not audio, 1 or 2: USB Audio Class version */
	char product[48];
	char maker[48];
	uint8_t config[1024];         /* the whole configuration descriptor */
	unsigned config_len;
};

/* The controller set up as a host (FIFOs, channels), after the port is
 * powered and reset; speed from HPRT0 */
void usb_host_init(unsigned speed);

/* Ask the device what it is: address 1, its descriptors, its names.
 * 0, or a negative error with the step it stopped at in *step */
int usb_host_enumerate(struct usb_host_device *d, int *step);

/* One control transfer to the device (address addr): 8 setup bytes, then
 * data in or out of buf. Bytes moved, or a negative error */
int usb_host_control(uint8_t addr, const uint8_t setup[8], void *buf, unsigned len);

/* Isochronous OUT to endpoint ep (audio): open, then pump often (every
 * 100 us or so); fill gives the next packet's bytes (at most max) */
void usb_host_iso_open(uint8_t addr, uint8_t ep, uint16_t mps);
void usb_host_iso_pump(unsigned (*fill)(uint8_t *buf, unsigned max));
void usb_host_iso_close(void);
void usb_host_iso_counts(uint32_t *sent, uint32_t *late, uint32_t *errors);

/* The counts and the channels' registers, as text (for the dongle's log) */
int usb_host_report(char *buf, unsigned n);

/* The descriptors, as text, to /.lossless/logs/usb-host.txt */
void usb_host_save(const struct usb_host_device *d, int err, int step);

#endif

/*
 * Where the music goes: the player's own output (the DAC, bit-perfect), a
 * USB-C DAC on its port (bit-perfect where it takes the rate), or
 * Bluetooth headphones. Playback writes here; it never knows which.
 *
 * Bluetooth takes the music as 16-bit stereo at the headphones' rate
 * (resample.c), through a short ring the Bluetooth thread reads in real
 * time.
 *
 * Later, two pairs of headphones at once (listening with a friend).
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef LOS_OUTPUT_H
#define LOS_OUTPUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- the audio thread (playback.c) ---- */
bool output_start(unsigned rate, unsigned bits, unsigned channels);
size_t output_write(const int32_t *frames, size_t count);   /* taken, never blocks */
uint64_t output_played(void);    /* frames heard since start (any thread) */
/* True once after the output started again mid-song (the EQ on or off, a
 * switch to or from Bluetooth or a USB-C DAC): what it had queued, not yet
 * heard, is gone. The audio thread's */
bool output_take_restart(void);
void output_pause(bool paused);
void output_stop(void);

/* EQ (eq.h): off is bit-perfect; on, the music goes out at 24 bits
 * through it. Any thread; the audio thread follows at its next write. */
#include "eq.h"
void output_set_eq(bool on, const int gains[EQ_BANDS]);

/* Mono: each stereo frame's two sides averaged and sent to both, for one
 * ear or one speaker. Off (the default) is bit-perfect; on, it changes the
 * samples (before the EQ and Bluetooth). Any thread, from the next write. */
void output_set_mono(bool on);

/* ---- the Bluetooth thread ---- */
/* Headphones are ready for audio at 'rate', or gone (0) */
void output_bluetooth(int rate);
/* 'frames' stereo frames for the headphones; false (and silence) if
 * nothing is playing to them */
bool output_bluetooth_read(int16_t *pcm, int frames);

/* Bluetooth is where the music goes (any thread) */
bool output_is_bluetooth(void);
/* A USB-C DAC on the port is where it goes (it comes before Bluetooth) */
bool output_is_usb(void);

#endif

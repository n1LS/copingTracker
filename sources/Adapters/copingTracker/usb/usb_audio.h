/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 *
 * USB audio out: the mix of the tracker as a stereo input of the USB host (UAC2, 44.1 kHz, 16 bit).
 *
 * The audio engine is not changed for it. The I2S output keeps running and stays the clock of the engine, the
 * frames it plays are copied to the USB endpoint as they are played. So the tracker behaves the same with or
 * without a host that listens. (With the audio out set to USB only, the audio driver holds the I2S data line low,
 * so the TRS output is silent.)
 *
 * The audio function is part of the USB configuration, so the choice is made once at boot (usb_start) and a change
 * needs a reboot.
 *
 * The endpoint wants a packet every millisecond and the main loop is not that regular (it draws, it reads the SD
 * card), so with USB audio the USB stack is run from an interrupt instead of from the main loop. Code that calls
 * into the USB stack outside of that interrupt has to hold usb_lock for the call.
 */

#ifndef _USB_AUDIO_H_
#define _USB_AUDIO_H_

#include <stdbool.h>
#include <stdint.h>

// The ids of the entities of the audio function, see usb_descriptors.cpp
#define USB_AUDIO_ENTITY_INPUT_TERMINAL 1
#define USB_AUDIO_ENTITY_OUTPUT_TERMINAL 3
#define USB_AUDIO_ENTITY_CLOCK 4
// The isochronous IN endpoint of the stream
#define USB_AUDIO_EP_IN 0x83

// Connects the device to the host, with or without the audio function. The USB stack is initialised but kept
// disconnected until then, as the choice comes from the config file on the SD card. Call once, on the core that
// runs the main loop.
void usb_start(bool audioOut);

// true when the device was started with the audio function
bool usb_audio_enabled();

// Keeps the USB interrupt service out while the caller uses the USB stack (tud_*). Nests. Does nothing without
// USB audio, in an interrupt handler and on the other core (as before, calls from there are not serialized).
void usb_lock();
void usb_unlock();

// The source of the audio, called by the audio driver.
// The DMA channel that plays the chunks, its transfer count tells how far a chunk has been played.
void usb_audio_set_source(unsigned int dmaChannel);
// The DMA channel just started to play frameCount stereo 16 bit frames from frames. They have to stay valid until
// usb_audio_chunk_end.
void usb_audio_chunk_begin(const void *frames, uint32_t frameCount);
// The chunk has been played (or is dropped), its frames are about to be reused.
void usb_audio_chunk_end();

#endif

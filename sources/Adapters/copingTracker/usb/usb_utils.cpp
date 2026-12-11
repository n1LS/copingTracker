/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file was part of the picoTracker firmware
 * This file is part of the copingTracker firmware
 */

#include "usb_utils.h"
#include "usb_audio.h"

void sendUSBMidiMessage(uint8_t const *midicmd, uint8_t len) {
  usb_lock();
  tud_midi_n_stream_write(0, 0, midicmd, len);
  usb_unlock();
}

// need to call this *very* regularly to allow tinyusb to
// service usb interupts
// (with USB audio out an interrupt does that, see usb_audio.h, then this is only the backstop)
void handleUSBInterrupts() {
  usb_lock();
  tud_task();
  usb_unlock();
}

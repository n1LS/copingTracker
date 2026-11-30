/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file was part of the picoTracker firmware
 * This file is part of the copingTracker firmware
 */

#include "input.h"
#include "gpio.h"
#include <stdio.h>

// the pins in ButtonMask bit order, bit i of the key mask is the pin i of this list
static constexpr uint8_t kInputPins[] = {INPUT_PIN_LIST};
static constexpr int kInputCount = sizeof(kInputPins) / sizeof(kInputPins[0]);

static constexpr bool inputPinsValid() {
  for (int i = 0; i < kInputCount; i++) {
    if (kInputPins[i] >= 32) {
      return false; // gpio_get_all() only reads the first 32 pins
    }
    for (int j = 0; j < i; j++) {
      if (kInputPins[i] == kInputPins[j]) {
        return false;
      }
    }
  }
  return true;
}
static_assert(inputPinsValid(), "INPUT_PIN_LIST needs distinct pins below 32");

uint16_t scanKeys() {
#ifdef USB_REMOTE_UI_INPUT
  // This reads a byte from USB serial input in non-blocking way, by using
  // param of 0 for immediate timeout and check for return of 255 for no
  // char read result ref: https://forums.raspberrypi.com/viewtopic.php?t=303964
  // the byte is expected to be sent by the remote UI client in the same bitmask
  // format as is returned by the picotracker hardware reading the gpio pins
  // group by the code below.
  // That bit mask is documented in the KEYPAD_BITS enum.
  char c = getchar_timeout_us(0);
  if (c != 0xFF) {
    // how to encode a 9bit bitmask into a 7bit char? (8th bit is not usable
    // because 0xFF means no result) answer: use MIDI style encoding, if bitmask
    // > 0x40 then set bit 7 to 1 to indicate 2 chars needed and then the next
    // char contains the remaining 3 bits
    int16_t mask = c & 0x3F;
    if (c & 0xFE) {
      // get remaining 3 bits from reading the next char:
      c = getchar_timeout_us(0);
      if (c != 0xFF) {
        mask += (c & 0x7) << 6;
      } else {
        // TODO: error missing follow up char!
      }
    }
    return mask;
  }
#endif
  // the buttons pull the pins low
  const uint32_t pins = ~gpio_get_all();
  uint16_t keys = 0;
  for (int i = 0; i < kInputCount; i++) {
    keys |= ((pins >> kInputPins[i]) & 1) << i;
  }
  return keys;
}

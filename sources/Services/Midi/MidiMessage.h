/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2018 Discodirt
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file was part of the picoTracker firmware
 * This file is part of the copingTracker firmware
 */

#pragma once

#include "Foundation/Observable.h"
#include "Foundation/Types/Types.h"

// if all 8 channels play a 4 note chord at once and we also send clock &
// start/stop messages & CCs
#define MIDI_MAX_MESG_QUEUE 8 * 4 + 2 + 3

struct MidiMessage : public I_ObservableData {
  enum Type {
    MIDI_NOTE_OFF = 0x80,
    MIDI_NOTE_ON = 0x90,
    MIDI_AFTERTOUCH = 0xA0,
    MIDI_CONTROL_CHANGE = 0xB0,
    MIDI_PROGRAM_CHANGE = 0xC0,
    MIDI_CHANNEL_AFTERTOUCH = 0xD0,
    MIDI_PITCH_BEND = 0xE0,
    MIDI_CHANNEL_PRESSURE = 0xD0,
    MIDI_POLY_PRESSURE = 0xA0,
    MIDI_CLOCK = 0xF8,
    MIDI_START = 0xFA,
    MIDI_CONTINUE = 0xFB,
    MIDI_STOP = 0xFC,
    MIDI_ACTIVE_SENSING = 0xFE,
    MIDI_SYSTEM_RESET = 0xFF,
  };

  static const unsigned char UNUSED_BYTE = 255;

  MidiMessage(unsigned char status = UNUSED_BYTE, unsigned char data1 = UNUSED_BYTE, unsigned char data2 = UNUSED_BYTE)
      : status_(status), data1_(data1), data2_(data2) {};

  //----------------------------------------------------------------------------

  inline MidiMessage::Type GetType() {
    return (MidiMessage::Type)(status_ & 0xF0);
  }

  //----------------------------------------------------------------------------

  unsigned char status_;
  unsigned char data1_;
  unsigned char data2_;
};

// MIDI Control Change numbers used throughout the firmware
enum MidiCC {
  CC_VOLUME = 0x07,
  CC_PAN = 0x0A,
  // 71 (sound controller 2) and 74 (sound controller 5) are the usual resonance and cutoff controllers
  CC_FILTER_RESONANCE = 0x47,
  CC_FILTER_CUTOFF = 0x4A,
  // All Notes Off (CC 123) – clears any lingering notes on a channel
  CC_ALL_NOTES_OFF = 0x7B
};

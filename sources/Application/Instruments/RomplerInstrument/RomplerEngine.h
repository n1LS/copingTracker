/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#pragma once

#include "Application/Instruments/EnvelopeGenerators.h"
#include "Application/Utils/fixed.h"
#include "Foundation/Constants/SineTable.h"
#include "config/AudioConstants.h"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Control rate (k-rate) updates run every ROMPLER_KRATE_SAMPLE_COUNT samples (441 Hz): the
// envelope, the ramps and the vibrato step at this rate
#define ROMPLER_KRATE_SAMPLE_COUNT (SAMPLE_RATE_HZ / 441)

/******************************************************************************
 * modulation state, stepped by the voice itself                              *
 ******************************************************************************/

// The commands that change the voice over time, a bit is set while one runs
enum rompler_mod_e : uint8_t {
  rmVolume = 1 << 0,   // volume slide (VOL)
  rmPan = 1 << 1,      // pan slide (PAN)
  rmSlide = 1 << 2,    // pitch slide (PSL), linear
  rmLegato = 1 << 3,   // legato (LEG), exponential
  rmFineTune = 1 << 4, // fine tune slide (PFN), exponential
  rmArp = 1 << 5,      // arpeggio (ARP), steps on table ticks
  rmVibrato = 1 << 6,  // vibrato (VIB)
};

// linear ramp, moves current towards target by speed per k-rate step, a speed of 0 jumps to the target
typedef struct rompler_ramp_t {
  fixed current;
  fixed target;
  fixed speed;

  inline void set(float newTarget, float newSpeed, float start) {
    target = fl2fp(newTarget);
    speed = (newSpeed == 0) ? 0 : fl2fp(newSpeed);
    current = fl2fp(start);
  }

  inline void step() {
    if (speed == 0) {
      current = target;
    } else if (current < target) {
      current = fp_add(current, speed);
      if (current > target) {
        current = target;
      }
    } else if (current > target) {
      current = fp_sub(current, speed);
      if (current < target) {
        current = target;
      }
    }
  }
} rompler_ramp_t;

// exponential ramp of a speed factor, multiplies current by speed per k-rate step (legato, fine tune)
typedef struct rompler_log_ramp_t {
  fixed current;
  fixed target;
  fixed speed;

  // speed is the factor going up, going down uses its inverse
  inline void set(float newTarget, float newSpeed, float start) {
    target = fl2fp(newTarget);
    current = fl2fp(start);
    if (target > current) {
      speed = fl2fp(newSpeed);
    } else {
      speed = (newSpeed == 0) ? 0 : fl2fp(1.0f / newSpeed);
    }
  }

  inline void step() {
    if (speed == 0) {
      current = target;
    } else if (speed > FP_ONE) {
      current = fp_mul(current, speed);
      if (current > target) {
        current = target;
        speed = 0;
      }
    } else if (current > target) {
      current = fp_mul_coef(current, speed);
      if (current < target) {
        current = target;
      }
    }
  }
} rompler_log_ramp_t;

// arpeggio: up to 5 steps of semitone offsets, one step per table tick
typedef struct rompler_arp_t {
  fixed current;    // speed factor of the current step
  uint8_t steps[5]; // semitone offset of each step, the first is the note itself
  uint8_t position; // current step
  uint8_t length;   // index of the last step, 0 = no steps

  // the 4 nibbles of the command value are the steps after the note, the last nonzero nibble ends the arpeggio
  // after one more step
  inline void set(uint16_t value) {
    int arp = value;
    int last = 0;
    steps[0] = 0;
    for (int i = 0; i < 4; i++) {
      steps[4 - i] = (arp & 0xF);
      if ((steps[4 - i] != 0) && (last == 0)) {
        // steps only has indices 0..4
        last = (i == 0) ? 4 : 5 - i;
      }
      arp = (arp & 0xFFF0) >> 4;
    }
    length = last;
    position = 0;
    current = FP_ONE;
  }

  inline void tick() {
    if (length == 0) {
      return;
    }
    position++;
    if (position > length || position >= sizeof(steps)) {
      position = 0;
    }
    // single precision: avoids soft-float double pow in the tick path
    current = fl2fp(powf(2.0f, (steps[position] & 0xF) / 12.0f));
  }
} rompler_arp_t;

// vibrato: sine lfo on the speed factor
typedef struct rompler_vibrato_t {
  fixed current;  // speed factor
  uint16_t phase; // lfo phase
  uint16_t rate;  // phase increment per step
  uint8_t depth;

  inline void set(uint8_t newRate, uint8_t newDepth) {
    depth = newDepth;
    rate = 1 + (newRate << 4);
    phase = 0;
    current = FP_ONE;
  }

  inline void step() {
    phase += rate;
    // sine is i16, depth u8 -> 23 bit value, shifted down by 10 bits gives a
    // range of 13 bits (~±0.26 -> four semitones)
    current = FP_ONE + ((sine_i16_interpolated_64(phase) * depth) >> 10);
  }
} rompler_vibrato_t;

/******************************************************************************
 * voice                                                                      *
 ******************************************************************************/

// (!) packed like the other voices, alignment has to be kept by hand: everything 4 bytes wide (and the structs
//     holding such members) sits on a 4-byte boundary or Cortex-M faults, the static_asserts below check it
#pragma pack(push, 1)
typedef struct rompler_voice_t {
  const int16_t *buffer; // interleaved sample frames of the note
  float position;        // position in the sample, in frames

  int32_t first;     // first frame played (start, loop start or slice start)
  int32_t loopStart; // loop start frame
  int32_t loopEnd;   // loop end frame (one past the last one played forward)

  fixed baseSpeed;  // speed of the note through the sample
  fixed speed;      // current speed, with the pitch commands
  fixed baseVolume; // volume the note was started with (0..255 in fixed)
  fixed volume;     // current volume, with the volume slide
  fixed basePan;    // pan the note was started with (0..254 in fixed)
  fixed pan;        // current pan, with the pan slide

  int32_t krateCount; // samples until the next k-rate step

  // position retrigger (RTG): every loop ticks the position moves by offset - loop ticks
  int16_t retrigLoop;
  int16_t retrigCount;
  int16_t retrigOffset;

  int16_t lastMidiNote; // note of the previous Render(), -1 = none yet (legato base)

  rompler_ramp_t volumeRamp; // offset to baseVolume
  rompler_ramp_t panRamp;    // offset to basePan
  rompler_ramp_t slide;      // speed factor
  rompler_log_ramp_t legato; // speed factor
  rompler_log_ramp_t fineTune;
  rompler_arp_t arp;
  rompler_vibrato_t vibrato;

  adsr_envelope_t envelope;

  uint8_t midiNote;     // current note
  uint8_t channelCount; // 1 mono, 2 stereo
  uint8_t loopMode;     // SampleInstrumentLoopMode
  uint8_t mods;         // the rompler_mod_e that run
  bool reverse;         // going backwards through the sample
  bool retrig;          // position retrigger on
  bool finished;        // nothing left to play

  uint8_t alignmentSentinel[3]; // pads the size to a multiple of 4

  // implementation ------------------------------------------------------------

  // puts the voice into a silent, well defined state. finished keeps Render()
  // from touching the (null) sample buffer before the first Start()
  inline void init() {
    memset(this, 0, sizeof(*this));
    finished = true;
    lastMidiNote = -1;
    speed = baseSpeed = FP_ONE;
  }

  // the speed factor of the pitch commands that run
  inline fixed pitch_factor() const {
    fixed factor = FP_ONE;
    if (mods & rmSlide) {
      factor = fp_mul(factor, slide.current);
    }
    if (mods & rmLegato) {
      factor = fp_mul(factor, legato.current);
    }
    if (mods & rmFineTune) {
      factor = fp_mul(factor, fineTune.current);
    }
    if (mods & rmArp) {
      factor = fp_mul(factor, arp.current);
    }
    if (mods & rmVibrato) {
      factor = fp_mul(factor, vibrato.current);
    }
    return factor;
  }

  // brings volume, pan and speed up to date with the commands
  inline void apply_mods() {
    volume = (mods & rmVolume) ? fp_add(baseVolume, volumeRamp.current) : baseVolume;
    pan = (mods & rmPan) ? fp_add(basePan, panRamp.current) : basePan;
    speed = fp_mul(baseSpeed, pitch_factor());
  }

  // once per table tick: the arpeggio steps, the vibrato steps here too
  inline void tick_table() {
    if (mods & rmArp) {
      arp.tick();
    }
    if (mods & rmVibrato) {
      vibrato.step();
    }
    apply_mods();
  }

  // once per k-rate step: the ramps and the vibrato
  inline void tick_krate() {
    if (mods & rmVolume) {
      volumeRamp.step();
    }
    if (mods & rmPan) {
      panRamp.step();
    }
    if (mods & rmSlide) {
      slide.step();
    }
    if (mods & rmLegato) {
      legato.step();
    }
    if (mods & rmFineTune) {
      fineTune.step();
    }
    if (mods & rmVibrato) {
      vibrato.step();
    }
    apply_mods();
  }

  // the speed factor the pitch commands have reached, 1.0 when none runs
  inline float pitch_ratio() const {
    return fp2fl(speed) / fp2fl(baseSpeed);
  }
} rompler_voice_t;
#pragma pack(pop)

static_assert((sizeof(rompler_voice_t) % 4) == 0, "rompler_voice_t size must be multiple of 4");
static_assert(offsetof(rompler_voice_t, position) % 4 == 0, "rompler_voice_t: position must be 4-byte aligned");
static_assert(offsetof(rompler_voice_t, krateCount) % 4 == 0, "rompler_voice_t: krateCount must be 4-byte aligned");
static_assert(offsetof(rompler_voice_t, volumeRamp) % 4 == 0, "rompler_voice_t: ramps must be 4-byte aligned");
static_assert(offsetof(rompler_voice_t, fineTune) % 4 == 0, "rompler_voice_t: ramps must be 4-byte aligned");
static_assert(offsetof(rompler_voice_t, arp) % 4 == 0, "rompler_voice_t: arp must be 4-byte aligned");
static_assert(offsetof(rompler_voice_t, vibrato) % 4 == 0, "rompler_voice_t: vibrato must be 4-byte aligned");
static_assert(offsetof(rompler_voice_t, envelope) % 4 == 0, "rompler_voice_t: envelope must be 4-byte aligned");

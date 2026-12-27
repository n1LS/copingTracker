/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#pragma once

#include "Application/Instruments/EnvelopeGenerators.h"
#include "Application/Instruments/Panning.h"
#include "Application/Utils/fixed.h"
#include "Foundation/Constants/SineTable.h"
#include "config/AudioConstants.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

// The sample playback shared by the sample based instruments (Slicer, Rompler). Like the chiptune engine the voice
// keeps all of its state, starts itself from a description of what to play (sampled_zone_t) and steps the commands
// itself. The instrument only decides which zone a note plays.

// Control rate (k-rate) updates run every sampledTicksKrate samples (441 Hz): the envelope, the ramps and the
// vibrato step at this rate. The table tick (tick()) comes from the player.
constexpr int32_t sampledTicksKrate = SAMPLE_RATE_HZ / 441;

// Time stretch (STR): a second head, the time head, moves through the sample at the speed of the note times the
// stretch. The read head plays at the speed of the note and jumps to the time head every window, it crossfades
// linearly from where it was to where it lands. Pitch and length of the note are independent this way.
constexpr int32_t sampledStretchWindow = 350; // frames between two jumps of the read head
constexpr int32_t sampledStretchFade = 50;    // frames the jump crossfades over
static_assert(sampledStretchFade > 0 && sampledStretchFade <= 255 && sampledStretchFade < sampledStretchWindow,
              "the fade has to be shorter than the window and fit in a byte");

// The loop modes of a zone, the order is the one of the saved loop mode option lists
enum SampleInstrumentLoopMode { SILM_ONESHOT = 0, SILM_LOOP, SILM_LOOP_PINGPONG, SILM_OSC, SILM_LOOPSYNC, SILM_LAST };

/******************************************************************************
 * zone: what a note plays, resolved by the instrument                        *
 ******************************************************************************/

typedef struct sampled_zone_t {
  const int16_t *buffer; // interleaved sample frames
  int32_t length;        // frames in the buffer
  int32_t start;         // first frame played (one shot, loop, ping pong)
  int32_t loopStart;     // loop start frame
  int32_t loopEnd;       // loop end frame (one past the last one played forward)
  int32_t sampleRate;    // rate the sample was recorded at
  int16_t rootNote;      // note that plays the sample at its own rate
  int16_t fineTune;      // signed, 0x80 is one semitone
  uint8_t channelCount;  // 1 mono, 2 stereo
  uint8_t loopMode;      // SampleInstrumentLoopMode
  uint8_t attack;        // envelope, 0..255
  uint8_t decay;
  uint8_t sustain;
  uint8_t release;
  uint8_t volume; // gain of the zone, 0..255 (255 = unity)
  bool slice;     // a slice: played once from start to loopEnd, not pitched by the note
} sampled_zone_t;

/******************************************************************************
 * modulation state, stepped by the voice itself                              *
 ******************************************************************************/

// The commands that change the voice over time, a bit is set while one runs
enum sampled_mod_e : uint8_t {
  smVolume = 1 << 0,   // volume slide (VOL)
  smPan = 1 << 1,      // pan slide (PAN)
  smSlide = 1 << 2,    // pitch slide (PSL), linear
  smLegato = 1 << 3,   // legato (LEG), exponential
  smFineTune = 1 << 4, // fine tune slide (PFN), exponential
  smArp = 1 << 5,      // arpeggio (ARP), steps on table ticks
  smVibrato = 1 << 6,  // vibrato (VIB)
  smStretch = 1 << 7,  // time stretch (STR)
};

// linear ramp, moves current towards target by speed per k-rate step, a speed of 0 jumps to the target
typedef struct sampled_ramp_t {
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
} sampled_ramp_t;

// exponential ramp of a speed factor, multiplies current by speed per k-rate step (legato, fine tune)
typedef struct sampled_log_ramp_t {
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
} sampled_log_ramp_t;

// arpeggio: up to 5 steps of semitone offsets, one step per table tick
typedef struct sampled_arp_t {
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
} sampled_arp_t;

// vibrato: sine lfo on the speed factor
typedef struct sampled_vibrato_t {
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
} sampled_vibrato_t;

// one head of the time stretch, the read, the fading and the time head all move like the read head of render()
typedef struct sampled_head_t {
  int32_t index;  // frame to the left of the head
  fixed frac;     // distance to it, 0..1
  bool backwards; // going backwards through the sample
  bool silent;    // ran out of a one shot

  inline void load(float position, bool inBackwards, bool inSilent) {
    index = int32_t(position);
    frac = fl2fp(position - float(index));
    backwards = inBackwards;
    silent = inSilent;
  }

  inline float stored() const {
    return float(index) + fp2fl(frac);
  }
} sampled_head_t;

/******************************************************************************
 * voice                                                                      *
 ******************************************************************************/

// (!) packed like the other voices, alignment has to be kept by hand: everything 4 bytes wide (and the structs
//     holding such members) sits on a 4-byte boundary or Cortex-M faults, the static_asserts below check it
#pragma pack(push, 1)
typedef struct sampled_voice_t {
  const int16_t *buffer; // interleaved sample frames of the note
  float position;        // position in the sample, in frames

  int32_t first;     // first frame played (start, loop start or slice start)
  int32_t loopStart; // loop start frame
  int32_t loopEnd;   // loop end frame (one past the last one played forward)
  int32_t length;    // frames in the buffer (play and loop offset commands)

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

  sampled_ramp_t volumeRamp; // offset to baseVolume
  sampled_ramp_t panRamp;    // offset to basePan
  sampled_ramp_t slide;      // speed factor
  sampled_log_ramp_t legato; // speed factor
  sampled_log_ramp_t fineTune;
  sampled_arp_t arp;
  sampled_vibrato_t vibrato;

  // time stretch (STR), see sampledStretchWindow
  sampled_log_ramp_t stretch; // speed factor of the time head to the read head
  float timePosition;         // time head, in frames
  float fadePosition;         // the read head of the previous window while it fades out, in frames
  int16_t grainCount;         // frames until the read head jumps to the time head
  uint8_t fadeCount;          // frames of the fade left
  uint8_t stretchSilent;      // bit 0: the read head ran out of a one shot, bit 1: the fading head did

  adsr_envelope_t envelope;

  uint8_t midiNote;     // current note
  uint8_t channelCount; // 1 mono, 2 stereo
  uint8_t loopMode;     // SampleInstrumentLoopMode
  uint8_t mods;         // the sampled_mod_e that run
  bool reverse;         // going backwards through the sample
  bool retrig;          // position retrigger on
  bool finished;        // nothing left to play
  uint8_t gain;         // volume of the zone (0..255), folded into baseVolume

  bool timeReverse; // the time head goes backwards (time stretch), pads the size to a multiple of 4 with fadeReverse
  bool fadeReverse; // the fading head goes backwards

  // implementation ------------------------------------------------------------

  // puts the voice into a silent, well defined state. finished keeps render()
  // from touching the (null) sample buffer before the first start()
  inline void init() {
    memset(this, 0, sizeof(*this));
    finished = true;
    lastMidiNote = -1;
    gain = 0xFF;
    speed = baseSpeed = FP_ONE;
  }

  // the effective volume (instrument and step volume folded) scaled by the zone, 255 keeps it as it is
  inline fixed scaled_volume(uint8_t inVolume) const {
    return i2fp((inVolume * gain + 127) / 255);
  }

  // the speed factor of the pitch commands that run
  inline fixed pitch_factor() const {
    fixed factor = FP_ONE;
    if (mods & smSlide) {
      factor = fp_mul(factor, slide.current);
    }
    if (mods & smLegato) {
      factor = fp_mul(factor, legato.current);
    }
    if (mods & smFineTune) {
      factor = fp_mul(factor, fineTune.current);
    }
    if (mods & smArp) {
      factor = fp_mul(factor, arp.current);
    }
    if (mods & smVibrato) {
      factor = fp_mul(factor, vibrato.current);
    }
    return factor;
  }

  // brings volume, pan and speed up to date with the commands
  inline void apply_mods() {
    volume = (mods & smVolume) ? fp_add(baseVolume, volumeRamp.current) : baseVolume;
    pan = (mods & smPan) ? fp_add(basePan, panRamp.current) : basePan;
    speed = fp_mul(baseSpeed, pitch_factor());
  }

  // once per table tick: the arpeggio steps, the vibrato steps here too
  inline void tick_table() {
    if (mods & smArp) {
      arp.tick();
    }
    if (mods & smVibrato) {
      vibrato.step();
    }
    apply_mods();
  }

  // once per k-rate step: the ramps and the vibrato
  inline void tick_krate() {
    if (mods & smVolume) {
      volumeRamp.step();
    }
    if (mods & smPan) {
      panRamp.step();
    }
    if (mods & smSlide) {
      slide.step();
    }
    if (mods & smLegato) {
      legato.step();
    }
    if (mods & smFineTune) {
      fineTune.step();
    }
    if (mods & smVibrato) {
      vibrato.step();
    }
    if (mods & smStretch) {
      stretch.step();
    }
    apply_mods();
  }

  // the speed factor the pitch commands have reached, 1.0 when none runs
  inline float pitch_ratio() const {
    return fp2fl(speed) / fp2fl(baseSpeed);
  }

  /****************************************************************************
   *  note on / off                                                           *
   ****************************************************************************/

  // starts the zone for a note. inVolume is the effective volume (0..255), inPan the pan (0..255). A retrigger
  // (there was an instrument on the step) forgets what the commands did, otherwise they go on. driverRate is the rate
  // of the audio driver, tickSampleCount the samples per player tick (loop sync).
  inline void note_on(const sampled_zone_t &zone, uint8_t note, uint8_t inVolume, uint8_t inPan, bool retrigger,
                      float driverRate, float tickSampleCount) {
    buffer = zone.buffer;
    channelCount = zone.channelCount;
    length = zone.length;
    gain = zone.volume;

    volume = baseVolume = scaled_volume(inVolume);
    // the render path mirrors the pan law at 254, 255 would index outside of it
    pan = basePan = i2fp(std::min<int>(inPan, 0xFE));

    loopStart = zone.loopStart;
    loopEnd = zone.loopEnd;
    const SampleInstrumentLoopMode mode = zone.slice ? SILM_ONESHOT : (SampleInstrumentLoopMode)zone.loopMode;
    loopMode = static_cast<uint8_t>(mode);
    reverse = false;

    switch (mode) {
      case SILM_ONESHOT:
      case SILM_LOOP:
      case SILM_LOOP_PINGPONG:
        // a sample recorded below the driver rate travels slower through the sample
        first = zone.start;
        position = float(first);
        baseSpeed = fl2fp(zone.sampleRate / driverRate);
        reverse = (loopEnd < position);
        break;

      case SILM_OSC:
        {
          const float freq = 261.6255653006f; // C3
          int span = loopEnd - loopStart;
          if (span == 0) {
            span = 1;
          }
          if (span < 0) {
            reverse = true;
            span = -span;
          }
          baseSpeed = fl2fp((freq * span) / driverRate);
          first = loopStart;
          if (retrigger) {
            position = float(first);
          }
          break;
        }

      case SILM_LOOPSYNC:
        {
          int span = loopEnd - loopStart;
          if (span < 0) {
            reverse = true;
            span = -span;
          }
          // the loop lasts 16 steps of 6 ticks
          int sampleCount = int(tickSampleCount);
          sampleCount *= (6 * 16);
          baseSpeed = fl2fp(span / float(sampleCount));
          first = loopStart;
          if (retrigger) {
            position = float(first);
          }
          break;
        }

      case SILM_LAST:
        break;
    }

    // octave & note difference from the root, a slice plays at the rate of the sample
    const float fine = float(zone.fineTune) / float(0x80);
    int offset = zone.slice ? 0 : note - zone.rootNote;
    while (offset > 127) {
      offset -= 12;
    }

    const fixed freqFactor = fl2fp(float(pow(2.0, (offset + fine) / 12.0)));
    baseSpeed = fp_mul(baseSpeed, freqFactor);
    speed = baseSpeed;

    envelope.set_attack(zone.attack);
    envelope.set_decay(zone.decay);
    envelope.set_sustain(zone.sustain);
    envelope.set_release(zone.release);
    envelope.trigger();

    krateCount = 0;
    finished = false;

    if (retrigger) {
      retrig = false;
      retrigLoop = 0;
      retrigCount = 0;
      retrigOffset = 0;
      mods = 0;
    } else if (mods & smStretch) {
      // the stretch goes on into the new note, its time head starts where the new note does
      sync_stretch();
    }
  }

  inline void note_off() {
    envelope.release_note();
  }

  inline void set_step_volume(uint8_t inVolume) {
    baseVolume = scaled_volume(inVolume);
    volume = (mods & smVolume) ? fp_add(baseVolume, volumeRamp.current) : baseVolume;
  }

  inline void set_pan(uint8_t inPan) {
    // the render path mirrors the pan law at 254, 255 would index outside of it
    basePan = i2fp(std::min<int>(inPan, 0xFE));
    pan = (mods & smPan) ? fp_add(basePan, panRamp.current) : basePan;
  }

  /****************************************************************************
   *  rendering                                                               *
   ****************************************************************************/

  // once per player tick, before render(): the table tick of the commands and the position retrigger
  inline void tick(float tickSampleCount) {
    if (mods) {
      tick_table();
    }

    if (retrig) {
      if (retrigCount == 0) {
        const int ticks = retrigOffset - retrigLoop;
        const long offset = long(ticks * tickSampleCount);
        position += offset * fp2fl(speed);
        if (position < 0) {
          position = 0;
        }
        if (mods & smStretch) {
          sync_stretch();
        }
        retrigCount = retrigLoop;
      }
      retrigCount--;
    }
  }

  // renders size interleaved stereo frames. interpolation 0 is linear, anything else nearest neighbour. filter is
  // called for every frame as filter(fixed *left, fixed *right, bool isMono), before the pan.
  template <typename Filter> inline void render(fixed *outBuffer, int size, int interpolation, Filter &&filter) {
    // a single cycle (OSC) is not stretched
    if ((mods & smStretch) && loopMode != SILM_OSC) {
      render_stretched(outBuffer, size, interpolation, filter);
      return;
    }
    const SampleInstrumentLoopMode mode = (SampleInstrumentLoopMode)loopMode;
    const int channels = channelCount;
    const int16_t *wavbuf = buffer;

    // volume (0..255) and envelope
    const fixed volscale = fl2fp(0.003921568627450980392156862745098f);
    fixed volfactor = fp_mul_coef(volume, volscale);
    volfactor = fp_mul(volfactor, (fixed)(envelope.value >> 1));

    // pan, once per buffer
    const int panIndex = std::clamp(fp2i(pan), 0, 0xFE);
    const fixed panLeft = panlaw[panIndex];
    const fixed panRight = panlaw[0xFE - panIndex];

    // input is the frame to the left of the position, fpPos the distance to it
    const int n = int(position);
    const int16_t *input = wavbuf + channels * n;
    fixed fpPos = fl2fp(position - n);

    bool backwards = reverse;
    fixed fpSpeed = backwards ? -speed : speed;

    const int16_t *loopPosition = wavbuf + loopStart * channels;
    const int16_t *lastSample = wavbuf + (loopEnd - (backwards ? 0 : 1)) * channels;

    constexpr fixed zerofive = FP_ONE / 2;
    int krate = krateCount;
    fixed *result = outBuffer;
    int count = size;

    while (count > 0) {
      // the end of the sample or loop
      if (!backwards ? (input >= lastSample) : (input < lastSample)) {
        switch (mode) {
          case SILM_ONESHOT:
            finished = true;
            break;
          case SILM_LOOP:
          case SILM_OSC:
          case SILM_LOOPSYNC:
            input = loopPosition;
            backwards = (loopPosition > lastSample);
            fpSpeed = backwards ? -speed : speed;
            break;
          case SILM_LOOP_PINGPONG:
            if (loopPosition > lastSample) {
              if (input <= lastSample || input >= loopPosition) {
                backwards = !backwards;
                fpSpeed = -fpSpeed;
              }
            } else {
              if (input >= lastSample || input <= loopPosition) {
                backwards = !backwards;
                fpSpeed = -fpSpeed;
              }
            }
            break;
          case SILM_LAST:
            break;
        }
      }

      if (finished) {
        // the rest of the buffer is silent, the mixer does not clear it
        memset(result, 0, count * 2 * sizeof(fixed));
        break;
      }

      // k-rate: envelope and commands
      if (krate-- == 0) {
        krate = sampledTicksKrate;

        if (envelope.tick()) {
          // the envelope is idle, the note is over after this sample
          finished = true;
        }

        if (mods) {
          tick_krate();
          volfactor = fp_mul(volume, volscale);
          fpSpeed = backwards ? -speed : speed;
        } else {
          // from the volume again, otherwise the envelope would be applied on top of the previous one
          volfactor = fp_mul(volume, volscale);
        }
        volfactor = fp_mul(volfactor, (fixed)(envelope.value >> 1));
      }

      // one frame, channel 0 is the left one, channel 1 the right one
      const int16_t *i1 = input;
      const int16_t *i2 = input + channels;
      fixed ch[2] = {0, 0};

      for (int i = 0; i < channels; i++) {
        fixed s1 = i2fp(*i1++);
        fixed s2 = i2fp(*i2++);

        if (interpolation == 0) {
          // linear
          s1 = fp_mul_coef(s1, fp_sub(FP_ONE, fpPos)) + fp_mul_coef(s2, fpPos);
        } else if (fpPos > zerofive) {
          // nearest neighbour
          s1 = s2;
        }
        ch[i] = fp_mul(s1, volfactor);
      }

      filter(&ch[0], &ch[1], channels == 1);

      // a mono sample (filter off) only has ch[0]
      *result++ = fp_mul_coef(ch[0], panLeft);
      *result++ = fp_mul_coef(ch[channels - 1], panRight);

      // the next position, fpPos stays relative to input
      fpPos = fp_add(fpPos, fpSpeed);
      const int delta = fp2i(fpPos);
      input += channels * delta;
      fpPos = fp_sub(fpPos, i2fp(delta));
      count--;
    }

    reverse = backwards;
    position = (input - wavbuf) / channels + fp2fl(fpPos);
    krateCount = krate;
  }

  /****************************************************************************
   *  time stretch                                                            *
   ****************************************************************************/

  // keeps a head in the zone the way render() keeps its read head there. Returns false when it ran out of a one shot.
  inline bool keep_in_zone(sampled_head_t &head) const {
    const bool forwardLoop = loopStart <= loopEnd;
    const int32_t low = forwardLoop ? loopStart : loopEnd;
    const int32_t high = forwardLoop ? loopEnd - 1 : loopStart;
    switch ((SampleInstrumentLoopMode)loopMode) {
      case SILM_LOOP_PINGPONG:
        if (!head.backwards && head.index >= high) {
          head.backwards = true;
        } else if (head.backwards && head.index <= low) {
          head.backwards = false;
        }
        return true;
      case SILM_LOOP:
      case SILM_OSC:
      case SILM_LOOPSYNC:
        if (forwardLoop ? (!head.backwards && head.index >= high) : (head.backwards && head.index < low)) {
          head.index = forwardLoop ? low : high;
        }
        return true;
      default:
        // one shot, forwards up to the last frame or backwards down to the loop end
        return head.backwards ? (head.index >= loopEnd) : (head.index < loopEnd - 1);
    }
  }

  // moves a head on by step (positive) frames in its direction
  inline bool step_head(sampled_head_t &head, fixed step) const {
    head.frac = fp_add(head.frac, head.backwards ? -step : step);
    const int32_t delta = fp2i(head.frac);
    head.index += delta;
    head.frac = fp_sub(head.frac, i2fp(delta));
    return keep_in_zone(head);
  }

  // the frame under a head, interpolated like render() does. A head that overshot the end of the buffer reads its last
  // frame.
  inline void read_head(const sampled_head_t &head, int interpolation, fixed *ch) const {
    const int channels = channelCount;
    const int32_t last = length - 1;
    const int32_t index = std::clamp<int32_t>(head.index, 0, last);
    const int16_t *i1 = buffer + channels * index;
    const int16_t *i2 = buffer + channels * std::min<int32_t>(index + 1, last);
    for (int i = 0; i < channels; i++) {
      fixed s1 = i2fp(i1[i]);
      const fixed s2 = i2fp(i2[i]);
      if (interpolation == 0) {
        s1 = fp_mul_coef(s1, fp_sub(FP_ONE, head.frac)) + fp_mul_coef(s2, head.frac);
      } else if (head.frac > FP_ONE / 2) {
        s1 = s2;
      }
      ch[i] = s1;
    }
  }

  // the time head starts over where the read head is, the next window starts from there (STR, POF, RTG)
  inline void sync_stretch() {
    timePosition = position;
    timeReverse = reverse;
    grainCount = sampledStretchWindow;
    fadeCount = 0;
    stretchSilent = 0;
  }

  // render() while the time stretch runs: the same volume, envelope, k-rate, filter and pan, the position comes from
  // the read head that jumps to the time head every window
  template <typename Filter>
  inline void render_stretched(fixed *outBuffer, int size, int interpolation, Filter &&filter) {
    const int channels = channelCount;

    const fixed volscale = fl2fp(0.003921568627450980392156862745098f);
    fixed volfactor = fp_mul_coef(volume, volscale);
    volfactor = fp_mul(volfactor, (fixed)(envelope.value >> 1));

    const int panIndex = std::clamp(fp2i(pan), 0, 0xFE);
    const fixed panLeft = panlaw[panIndex];
    const fixed panRight = panlaw[0xFE - panIndex];

    sampled_head_t read, fade, time;
    read.load(position, reverse, (stretchSilent & 1) != 0);
    fade.load(fadePosition, fadeReverse, (stretchSilent & 2) != 0);
    time.load(timePosition, timeReverse, false);
    int grain = grainCount;
    int fadeLeft = fadeCount;
    fixed timeStep = fp_mul(speed, stretch.current);

    int krate = krateCount;
    fixed *result = outBuffer;
    int count = size;

    while (count > 0) {
      if (finished) {
        // the rest of the buffer is silent, the mixer does not clear it
        memset(result, 0, count * 2 * sizeof(fixed));
        break;
      }

      // the next window: the read head jumps to the time head, the one it leaves fades out
      if (grain <= 0) {
        fade = read;
        read = time;
        fadeLeft = sampledStretchFade;
        grain = sampledStretchWindow;
      }

      // k-rate: envelope and commands
      if (krate-- == 0) {
        krate = sampledTicksKrate;
        if (envelope.tick()) {
          finished = true;
        }
        if (mods) {
          tick_krate();
          timeStep = fp_mul(speed, stretch.current);
        }
        volfactor = fp_mul(volume, volscale);
        volfactor = fp_mul(volfactor, (fixed)(envelope.value >> 1));
      }

      fixed ch[2] = {0, 0};
      if (!read.silent) {
        read_head(read, interpolation, ch);
      }
      if (fadeLeft > 0) {
        // linear from the head that was playing to the one that jumped, the old one is at full weight first
        fixed old[2] = {0, 0};
        if (!fade.silent) {
          read_head(fade, interpolation, old);
        }
        const fixed weight = (fadeLeft * FP_ONE) / sampledStretchFade;
        for (int i = 0; i < channels; i++) {
          ch[i] = fp_mul_coef(old[i], weight) + fp_mul_coef(ch[i], fp_sub(FP_ONE, weight));
        }
      }
      for (int i = 0; i < channels; i++) {
        ch[i] = fp_mul(ch[i], volfactor);
      }

      filter(&ch[0], &ch[1], channels == 1);

      *result++ = fp_mul_coef(ch[0], panLeft);
      *result++ = fp_mul_coef(ch[channels - 1], panRight);

      // move the heads on, the note is over when the time head runs out of a one shot
      if (!read.silent && !step_head(read, speed)) {
        read.silent = true;
      }
      if (fadeLeft > 0) {
        if (!fade.silent && !step_head(fade, speed)) {
          fade.silent = true;
        }
        fadeLeft--;
      }
      if (!step_head(time, timeStep)) {
        finished = true;
      }
      grain--;
      count--;
    }

    position = read.stored();
    reverse = read.backwards;
    fadePosition = fade.stored();
    fadeReverse = fade.backwards;
    timePosition = time.stored();
    timeReverse = time.backwards;
    grainCount = int16_t(grain);
    fadeCount = uint8_t(fadeLeft);
    stretchSilent = (read.silent ? 1 : 0) | (fade.silent ? 2 : 0);
    krateCount = krate;
  }

  /****************************************************************************
   *  command processing                                                      *
   ****************************************************************************/

  // moves the loop by value frames, above 0x8000 backwards
  void command_loop_offset(uint16_t value) {
    if (value > 0x8000) {
      value = 0x10000 - value;
      if (loopStart > value) {
        loopEnd -= value;
        loopStart -= value;
      }
    } else {
      if (loopEnd + value < length) {
        loopEnd += value;
        loopStart += value;
      }
    }
  }

  // high byte: absolute position in 1/256 of the sample, low byte: signed relative move
  void command_play_offset(uint16_t value) {
    const int wavSize = length;
    const float chunkSize = wavSize / 256.0f;
    const int absolute = value >> 8;
    if (absolute != 0) {
      position = chunkSize * absolute;
    }
    int relative = value & 0xFF;
    if (relative > 127) {
      relative = relative - 256;
    }
    position += relative * chunkSize;
    while (position < 0) {
      position = wavSize + position;
    }
    while (position >= wavSize) {
      position -= wavSize;
    }
    if (mods & smStretch) {
      sync_stretch();
    }
  }

  void command_arp(uint16_t value) {
    arp.set(value);
    mods |= smArp;
  }

  // high byte: duration in ticks, low byte: target volume
  void command_volume(uint16_t value, float tickSampleCount) {
    const float target = float(value & 0xFF);
    float rampSpeed = float(value >> 8);
    const float start = fp2fl(volume);
    const float base = fp2fl(baseVolume);
    const int sampleCount = int(4 * tickSampleCount);
    rampSpeed = (rampSpeed == 0) ? 0 : fabs(target - start) * sampledTicksKrate / rampSpeed / sampleCount;
    volumeRamp.set(target - base, rampSpeed, start - base);
    mods |= smVolume;
  }

  // high byte: duration in ticks, low byte: target pan
  void command_pan(uint16_t value, float tickSampleCount) {
    float target = float(value & 0xFF);
    if (target == 0xFF) {
      target = 0xFE;
    }
    float rampSpeed = float(value >> 8);
    const float start = fp2fl(pan);
    const float base = fp2fl(basePan);
    const int sampleCount = int(4 * tickSampleCount);
    rampSpeed = (rampSpeed == 0) ? 0 : fabs(target - start) * sampledTicksKrate / rampSpeed / sampleCount;
    panRamp.set(target - base, rampSpeed, start - base);
    mods |= smPan;
  }

  // high byte: speed, low byte: signed semitones
  void command_pitch_slide(uint16_t value) {
    const int pitch = (int8_t)(value & 0xFF);
    float rampSpeed = float(value >> 8);
    const float target = float(pow(2.0, pitch / 12.0));
    const float start = pitch_ratio();
    rampSpeed = (rampSpeed == 0) ? 0.0f : fp2fl(speed) * 255.0f / rampSpeed / sampledTicksKrate / 32.0f;
    slide.set(target, rampSpeed, start);
    mods |= smSlide;
  }

  // high byte: speed, low byte: signed semitones, 0 slides from the previous note
  void command_legato(uint16_t value) {
    int pitch = (int8_t)(value & 0xFF);
    float rampSpeed = float(value >> 8);
    float target, start;
    if (pitch == 0) {
      pitch = lastMidiNote - midiNote;
      target = 1.0f;
      start = float(pow(2.0f, pitch / 12.0f));
    } else {
      start = pitch_ratio();
      target = float(pow(2.0f, pitch / 12.0f));
    }
    rampSpeed = (rampSpeed == 0) ? 0.0f : float(1 + 50.0 / sampledTicksKrate / rampSpeed);
    legato.set(target, rampSpeed, start);
    mods |= smLegato;
  }

  // high byte: speed, low byte: signed fraction of a semitone (0x80 = one semitone)
  void command_fine_tune(uint16_t value) {
    float semi = (value & 0xFF) / float(0x80);
    if (semi > 1) {
      semi = semi - 2;
    }
    float rampSpeed = float(value >> 8);
    const float start = (mods & smFineTune) ? fp2fl(fineTune.current) : 1.0f;
    const float target = float(pow(2.0f, semi / 12.0f));
    rampSpeed = (rampSpeed == 0) ? 0.0f : float(1 + 50.0 / sampledTicksKrate / rampSpeed);
    fineTune.set(target, rampSpeed, start);
    mods |= smFineTune;
  }

  // low byte: ticks before the repeat, high byte: ticks to offset at each repeat
  void command_retrigger(uint16_t value) {
    const uint8_t loop = value & 0xFF;
    if (loop != 0) {
      retrig = true;
      retrigLoop = loop;
      retrigCount = loop;
      retrigOffset = value >> 8;
    } else {
      retrig = false;
    }
  }

  // high byte: rate, low byte: depth
  void command_vibrato(uint16_t value) {
    vibrato.set(value >> 8, value & 0xFF);
    mods |= smVibrato;
  }

  // high byte: speed (0 jumps), low byte: stretch on a log scale, 0x01 (0.25x, slower) over 0x80 (1x) to 0xFF (4x,
  // faster), 63.5 steps per octave. 0x00 turns it off at once, the note goes on from where the read head is.
  void command_time_stretch(uint16_t value) {
    const int amount = value & 0xFF;
    if (amount == 0) {
      mods &= ~smStretch;
      return;
    }
    float rampSpeed = float(value >> 8);
    const float start = (mods & smStretch) ? fp2fl(stretch.current) : 1.0f;
    const float target = powf(2.0f, float(amount - 0x80) / 63.5f);
    rampSpeed = (rampSpeed == 0) ? 0.0f : float(1 + 50.0 / sampledTicksKrate / rampSpeed);
    stretch.set(target, rampSpeed, start);
    if (!(mods & smStretch)) {
      // the time head starts where the note plays now
      sync_stretch();
    }
    mods |= smStretch;
  }
} sampled_voice_t;
#pragma pack(pop)

static_assert((sizeof(sampled_voice_t) % 4) == 0, "sampled_voice_t size must be multiple of 4");
static_assert(offsetof(sampled_voice_t, position) % 4 == 0, "sampled_voice_t: position must be 4-byte aligned");
static_assert(offsetof(sampled_voice_t, krateCount) % 4 == 0, "sampled_voice_t: krateCount must be 4-byte aligned");
static_assert(offsetof(sampled_voice_t, volumeRamp) % 4 == 0, "sampled_voice_t: ramps must be 4-byte aligned");
static_assert(offsetof(sampled_voice_t, fineTune) % 4 == 0, "sampled_voice_t: ramps must be 4-byte aligned");
static_assert(offsetof(sampled_voice_t, arp) % 4 == 0, "sampled_voice_t: arp must be 4-byte aligned");
static_assert(offsetof(sampled_voice_t, vibrato) % 4 == 0, "sampled_voice_t: vibrato must be 4-byte aligned");
static_assert(offsetof(sampled_voice_t, stretch) % 4 == 0, "sampled_voice_t: stretch must be 4-byte aligned");
static_assert(offsetof(sampled_voice_t, timePosition) % 4 == 0, "sampled_voice_t: timePosition must be 4-byte aligned");
static_assert(offsetof(sampled_voice_t, envelope) % 4 == 0, "sampled_voice_t: envelope must be 4-byte aligned");

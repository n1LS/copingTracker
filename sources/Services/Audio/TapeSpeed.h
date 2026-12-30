/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#pragma once

#include "Application/Utils/fixed.h"
#include <cstdint>

// Tape slowdown (TAP command): the whole engine (sequencer, instruments, effects) runs at a fraction of the output
// rate, like a tape that slows down. Each output block renders fewer engine frames, which are stretched back to the
// block length with linear interpolation, so pitch and tempo drop together.
//
// Usage per block of n output frames:
//   int m = tape.BeginBlock(n); // engine frames to render
//   render m frames into buffer + (n - m) * 2
//   tape.Process(buffer, n);    // stretches them to n frames at buffer
//
// The speed ramps linearly in output time (real time), so a slowdown towards standstill still arrives on time. At
// full speed with no ramp running the tape is bypassed (m == n, Process() does nothing).
//
// Speed and phase are Q2.30 (1.0 = 1 << 30): a ramp over minutes still moves by a nonzero step every frame.
class TapeSpeed {
public:
  static constexpr int32_t ONE = 1 << 30;
  // slowest speed, TAP bb = 00 (1/256 of the normal speed)
  static constexpr int32_t MIN_SPEED = ONE >> 8;

  TapeSpeed() {
    Reset();
  }

  // back to full speed right away (stop of the playback)
  void Reset() {
    speed_ = target_ = ONE;
    step_ = 0;
    frac_ = 0;
    pending_ = false;
    active_ = false;
    a_[0] = a_[1] = b_[0] = b_[1] = 0;
    last_[0] = last_[1] = 0;
  }

  // TAP aabb: ramp to speed (bb + 1) / 256 over rampFrames output frames, 0 = right away. Takes effect with the next
  // block, the frame count of the current one is already fixed.
  void Set(uint8_t bb, int32_t rampFrames) {
    pendingTarget_ = (bb == 0xFF) ? ONE : (int32_t)(((int64_t)(bb + 1) * ONE) >> 8);
    pendingFrames_ = (rampFrames < 0) ? 0 : rampFrames;
    pending_ = true;
  }

  bool IsActive() const {
    return active_;
  }

  // current speed, ONE = full speed
  int32_t Speed() const {
    return speed_;
  }

  // starts a block of n output frames, returns the engine frames to render for it (at most n)
  int BeginBlock(int n) {
    if (pending_) {
      pending_ = false;
      target_ = pendingTarget_;
      if (pendingFrames_ == 0) {
        speed_ = target_;
        step_ = 0;
      } else {
        step_ = (int32_t)(((int64_t)target_ - speed_) / pendingFrames_);
        if (step_ == 0 && target_ != speed_) {
          step_ = (target_ > speed_) ? 1 : -1;
        }
      }
      if (!active_ && (speed_ != ONE || target_ != ONE)) {
        // from the bypass: hold the last frame until the first new one arrives
        active_ = true;
        frac_ = 0;
        a_[0] = b_[0] = last_[0];
        a_[1] = b_[1] = last_[1];
      }
    }
    if (!active_) {
      return n;
    }

    // simulate the phase to count the frames this block consumes
    int32_t speed = speed_;
    int32_t frac = frac_;
    int m = 0;
    for (int i = 0; i < n; i++) {
      speed = nextSpeed(speed);
      frac += speed;
      if (frac >= ONE) {
        frac -= ONE;
        m++;
      }
    }
    frames_ = m;
    return m;
  }

  // stretches the frames_ engine frames at buffer + (n - frames_) * 2 to n output frames at buffer (interleaved
  // stereo). Writing never overtakes reading: per output frame at most one engine frame is consumed.
  void Process(fixed *buffer, int n) {
    if (!active_) {
      if (n > 0) {
        last_[0] = buffer[(n - 1) * 2];
        last_[1] = buffer[(n - 1) * 2 + 1];
      }
      return;
    }

    const fixed *src = buffer + (n - frames_) * 2;
    fixed *dst = buffer;
    for (int i = 0; i < n; i++) {
      speed_ = nextSpeed(speed_);
      frac_ += speed_;
      if (frac_ >= ONE) {
        frac_ -= ONE;
        a_[0] = b_[0];
        a_[1] = b_[1];
        b_[0] = *src++;
        b_[1] = *src++;
      }
      *dst++ = lerp(a_[0], b_[0], frac_);
      *dst++ = lerp(a_[1], b_[1], frac_);
    }
    if (n > 0) {
      last_[0] = buffer[(n - 1) * 2];
      last_[1] = buffer[(n - 1) * 2 + 1];
    }

    // back at full speed: hand over to the bypass. The bypass plays the newest frame, the output skips the fraction
    // of one frame it lagged behind, which is not audible.
    if (speed_ == ONE && target_ == ONE && !pending_) {
      active_ = false;
    }
  }

private:
  inline int32_t nextSpeed(int32_t speed) const {
    if (step_ > 0) {
      speed += step_;
      if (speed > target_) {
        speed = target_;
      }
    } else if (step_ < 0) {
      speed += step_;
      if (speed < target_) {
        speed = target_;
      }
    }
    return speed;
  }

  static inline fixed lerp(fixed a, fixed b, int32_t frac) {
    return (fixed)(a + (((int64_t)b - a) * frac >> 30));
  }

  int32_t speed_;  // current speed, Q2.30
  int32_t target_; // speed the ramp goes to
  int32_t step_;   // speed change per output frame, 0 = no ramp
  int32_t frac_;   // position between a_ and b_, Q2.30 in [0, 1)
  int32_t pendingTarget_ = ONE;
  int32_t pendingFrames_ = 0;
  int frames_ = 0; // engine frames of the current block
  fixed a_[2];     // engine frame before the position
  fixed b_[2];     // engine frame after the position
  fixed last_[2];  // last output frame, the start of a slowdown out of the bypass
  bool pending_;
  bool active_;
};

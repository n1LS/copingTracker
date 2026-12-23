/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _TEXT_REPLACEMENT_ANIMATION_H_
#define _TEXT_REPLACEMENT_ANIMATION_H_

#include "Animation.h"

// Turns a text on one line into another one letter by letter, the letters switch in a random order. The shorter of the
// two texts is padded with spaces. Only the letters that differ take part, they are spread evenly over the frames: the
// first frame shows the source, the target is what the view draws itself once the animation is done.
class TextReplacementAnimation : public Animation {
public:
  static constexpr int MaxLength = 32;

  // x, y: the first cell of the text. frames: how many frames the animation takes (at least 1), seed: of the random
  // order. Texts longer than MaxLength are cut.
  TextReplacementAnimation(int x, int y, const char *source, const char *target, int frames, uint32_t seed);

  bool Step() override;
  void Draw(AnimationCanvas &canvas) override;

  // the length of the padded texts
  int Length() const {
    return length_;
  }
  // how many letters differ between the padded texts
  int ChangeCount() const {
    return changeCount_;
  }
  // how many of the differing letters show the target in the current frame
  int SwitchedCount() const;

private:
  int16_t x_;
  int16_t y_;
  uint8_t length_;
  uint8_t changeCount_;
  uint8_t frame_;
  uint8_t frames_;
  char source_[MaxLength + 1];
  char target_[MaxLength + 1];
  // the positions of the differing letters, in the order they switch to the target
  uint8_t order_[MaxLength];
};

#endif

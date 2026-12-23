/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "TextReplacementAnimation.h"

namespace {

// small xorshift32, the same seed gives the same order on every platform
uint32_t NextRandom(uint32_t &state) {
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}

// copies at most MaxLength chars, returns how many
int CopyText(char *dest, const char *text) {
  int n = 0;
  if (text) {
    while (n < TextReplacementAnimation::MaxLength && text[n]) {
      dest[n] = text[n];
      n++;
    }
  }
  return n;
}

} // namespace

TextReplacementAnimation::TextReplacementAnimation(int x, int y, const char *source, const char *target, int frames,
                                                   uint32_t seed)
    : x_(static_cast<int16_t>(x)), y_(static_cast<int16_t>(y)), length_(0), changeCount_(0), frame_(0), frames_(1) {
  int sourceLength = CopyText(source_, source);
  int targetLength = CopyText(target_, target);
  int length = sourceLength > targetLength ? sourceLength : targetLength;
  length_ = static_cast<uint8_t>(length);

  // pad the shorter text so both can be compared cell by cell
  for (int i = sourceLength; i < length; i++) {
    source_[i] = ' ';
  }
  for (int i = targetLength; i < length; i++) {
    target_[i] = ' ';
  }
  source_[length] = 0;
  target_[length] = 0;

  if (frames < 1) {
    frames = 1;
  }
  if (frames > 255) {
    frames = 255;
  }
  frames_ = static_cast<uint8_t>(frames);

  int count = 0;
  for (int i = 0; i < length; i++) {
    if (source_[i] != target_[i]) {
      order_[count++] = static_cast<uint8_t>(i);
    }
  }
  changeCount_ = static_cast<uint8_t>(count);

  // fisher-yates, a zero state would stay zero in xorshift
  uint32_t state = seed ? seed : 0x9E3779B9u;
  for (int i = count - 1; i > 0; i--) {
    int j = static_cast<int>(NextRandom(state) % static_cast<uint32_t>(i + 1));
    uint8_t tmp = order_[i];
    order_[i] = order_[j];
    order_[j] = tmp;
  }
}

int TextReplacementAnimation::SwitchedCount() const {
  int switched = (changeCount_ * frame_ + frames_ - 1) / frames_;
  return switched > changeCount_ ? changeCount_ : switched;
}

bool TextReplacementAnimation::Step() {
  if (frame_ < frames_) {
    frame_++;
  }
  return frame_ < frames_;
}

void TextReplacementAnimation::Draw(AnimationCanvas &canvas) {
  // the frame is put together first, so every cell takes one change of the canvas
  char text[MaxLength];
  for (int i = 0; i < length_; i++) {
    text[i] = source_[i];
  }
  const int switched = SwitchedCount();
  for (int k = 0; k < switched; k++) {
    const int i = order_[k];
    text[i] = target_[i];
  }
  for (int i = 0; i < length_; i++) {
    canvas.SetChar(x_ + i, y_, text[i]);
  }
}

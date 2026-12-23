/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _ANIMATION_H_
#define _ANIMATION_H_

#include "Foundation/Types/GraphicTypes.h"
#include <stdint.h>

// The text screen an animation draws on, for one flush. Every cell it changes is remembered and put back after the
// flush, the screen the view drew is never changed for longer than that. Only the characters are changed, the colors
// and the fonts on the screen stay, so the focus highlight and the colors of the view show through.
class AnimationCanvas {
public:
  static constexpr int MaxChanges = 256;

  // starts a flush on the screen, the changes of the last one have to be restored
  void Begin(ScreenCharacter *screen, int width, int height) {
    screen_ = screen;
    width_ = width;
    height_ = height;
    changeCount_ = 0;
  }

  int Width() const {
    return width_;
  }
  int Height() const {
    return height_;
  }

  // the character of the cell, 0 outside of the screen
  char GetChar(int x, int y) const;
  // cells outside of the screen are skipped, as well as changes past MaxChanges in one flush
  void SetChar(int x, int y, char c);

  // puts the cells back the way the view drew them, newest change first
  void Restore();

private:
  struct Change {
    uint16_t index;
    ScreenCharacter previous;
  };

  ScreenCharacter *screen_ = nullptr;
  int width_ = 0;
  int height_ = 0;
  Change changes_[MaxChanges];
  int changeCount_ = 0;
};

// An animation in a slot of the AnimationPool. It lives in the storage of the slot, it can't own anything outside of
// it (there is no heap), and it is destroyed when it is done or cancelled.
class Animation {
public:
  virtual ~Animation() = default;

  // moves the animation on by one frame, once per animation update (30 times a second). Returns false when it is done,
  // it is removed then and not drawn again.
  virtual bool Step() = 0;

  // draws the current frame, this can be called more than once per frame (every flush)
  virtual void Draw(AnimationCanvas &canvas) = 0;
};

#endif

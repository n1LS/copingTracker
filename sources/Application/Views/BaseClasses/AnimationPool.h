/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _ANIMATION_POOL_H_
#define _ANIMATION_POOL_H_

#include "Animation.h"
#include <new>
#include <stddef.h>
#include <type_traits>

class View;

// The animations on the screen, one pool for the app with a fixed number of slots. Only the view on the screen (the
// owner) can queue animations, switching to another view cancels all of them. AppWindow drives the pool: Tick() once
// per animation update, Apply() / Restore() around every flush to the display.
class AnimationPool {
public:
  static constexpr int SlotCount = 8;
  static constexpr size_t SlotSize = 160;
  static constexpr int InvalidSlot = -1;

  // copies the animation into a free slot, returns the slot or InvalidSlot when the requester is not the view on the
  // screen or all the slots are taken
  template <typename T> static int QueueAnimation(const View &requester, const T &animation) {
    static_assert(std::is_base_of<Animation, T>::value, "an animation derives from Animation");
    static_assert(sizeof(T) <= SlotSize, "the animation does not fit into a slot, raise AnimationPool::SlotSize");
    static_assert(alignof(T) <= alignof(max_align_t), "the animation needs a bigger alignment than a slot has");
    const int slot = freeSlot(requester);
    if (slot == InvalidSlot) {
      return InvalidSlot;
    }
    slots_[slot].animation = new (slots_[slot].storage) T(animation);
    return slot;
  }

  // ends the animation in the slot, nothing happens when the slot is free (or out of range)
  static void Cancel(int slot);
  static void CancelAll();
  static bool IsRunning(int slot);
  static int RunningCount();

  // the view on the screen, a different one cancels all the animations
  static void SetOwner(const View *owner);
  static const View *Owner() {
    return owner_;
  }

  // moves every animation on by one frame, the ones that are done are removed
  static void Tick();
  // draws the animations onto the screen, Restore() has to follow after the screen is sent to the display
  static void Apply(ScreenCharacter *screen, int width, int height);
  static void Restore();

private:
  struct Slot {
    alignas(max_align_t) unsigned char storage[SlotSize];
    Animation *animation = nullptr;
  };

  static int freeSlot(const View &requester);

  static Slot slots_[SlotCount];
  static const View *owner_;
  // the canvas of the flush, it holds the changes between Apply() and Restore()
  static AnimationCanvas canvas_;
};

#endif

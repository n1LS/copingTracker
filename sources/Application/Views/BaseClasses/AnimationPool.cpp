/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "AnimationPool.h"

AnimationPool::Slot AnimationPool::slots_[AnimationPool::SlotCount];
const View *AnimationPool::owner_ = nullptr;
AnimationCanvas AnimationPool::canvas_;

char AnimationCanvas::GetChar(int x, int y) const {
  if (x < 0 || y < 0 || x >= width_ || y >= height_) {
    return 0;
  }
  return static_cast<char>(screen_[x + y * width_].character);
}

void AnimationCanvas::SetChar(int x, int y, char c) {
  if (x < 0 || y < 0 || x >= width_ || y >= height_ || changeCount_ >= MaxChanges) {
    return;
  }
  const int index = x + y * width_;
  changes_[changeCount_++] = {static_cast<uint16_t>(index), screen_[index]};
  screen_[index].character = static_cast<uint8_t>(c);
}

void AnimationCanvas::Restore() {
  // newest first, so a cell changed twice ends up the way the view drew it
  while (changeCount_ > 0) {
    const Change &change = changes_[--changeCount_];
    screen_[change.index] = change.previous;
  }
}

int AnimationPool::freeSlot(const View &requester) {
  if (&requester != owner_) {
    return InvalidSlot;
  }
  for (int i = 0; i < SlotCount; i++) {
    if (!slots_[i].animation) {
      return i;
    }
  }
  return InvalidSlot;
}

void AnimationPool::Cancel(int slot) {
  if (slot < 0 || slot >= SlotCount || !slots_[slot].animation) {
    return;
  }
  slots_[slot].animation->~Animation();
  slots_[slot].animation = nullptr;
}

void AnimationPool::CancelAll() {
  for (int i = 0; i < SlotCount; i++) {
    Cancel(i);
  }
}

bool AnimationPool::IsRunning(int slot) {
  return slot >= 0 && slot < SlotCount && slots_[slot].animation;
}

int AnimationPool::RunningCount() {
  int count = 0;
  for (int i = 0; i < SlotCount; i++) {
    count += slots_[i].animation ? 1 : 0;
  }
  return count;
}

void AnimationPool::SetOwner(const View *owner) {
  if (owner != owner_) {
    CancelAll();
    owner_ = owner;
  }
}

void AnimationPool::Tick() {
  for (int i = 0; i < SlotCount; i++) {
    if (slots_[i].animation && !slots_[i].animation->Step()) {
      Cancel(i);
    }
  }
}

void AnimationPool::Apply(ScreenCharacter *screen, int width, int height) {
  // a flush that did not restore puts the cells back first
  canvas_.Restore();
  canvas_.Begin(screen, width, height);
  for (int i = 0; i < SlotCount; i++) {
    if (slots_[i].animation) {
      slots_[i].animation->Draw(canvas_);
    }
  }
}

void AnimationPool::Restore() {
  canvas_.Restore();
}

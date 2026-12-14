/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _SAMPLE_STREAM_H_
#define _SAMPLE_STREAM_H_

#include "SampleStreamConfig.h"
#include "System/FileSystem/FileSystem.h"
#include <cstdint>

// A StreamSlot plays one streamed sample for one voice. It keeps two neighbouring pages of the
// WAV file in RAM (the "window") and moves the window when the voice runs out of it.
//
// The renderer addresses the window as if the whole sample were in memory: Base() is a virtual
// base pointer such that Base() + frame * frameBytes is where `frame` lives while it is inside
// the window. Frames outside the window must not be touched; Ensure() moves the window, which
// changes Base().
//
// All calls except Invalidate come from the render thread.
class StreamSlot {
public:
  static constexpr uint32_t kPageBytes = STREAM_PAGE_BYTES;
  static constexpr uint32_t kWindowBytes = 2 * kPageBytes;

  // Number of frames the window keeps behind the playing position, downsampling reads earlier
  // frames than the position. A quarter of a page; the renderer limits downsampling to it.
  static uint32_t Margin(uint32_t channels) {
    return kPageBytes / (channels * 2) / 4;
  }

  // A frame is usable while LowOkFrame() <= frame < HighOkFrame(); anything else needs Ensure()
  // first. A side has no limit (INT32_MIN / INT32_MAX) when the window touches the start or the
  // end of the sample. Without a window every frame is outside.
  int32_t LowOkFrame() const {
    return lowOk_;
  }
  int32_t HighOkFrame() const {
    return highOk_;
  }

  char *Base() const {
    return base_;
  }

  // Makes frames [frame - Margin(), frame + 1] resident. `reverse` picks the side the window
  // extends to. False if the SD card could not be read.
  bool Ensure(int32_t frame, bool reverse);

  // True if `owner` still owns the slot with the generation it was given
  bool IsOwnedBy(const void *owner, uint32_t generation) const {
    return owner_ == owner && generation_ == generation;
  }
  uint32_t Generation() const {
    return generation_;
  }
  void Touch();

private:
  friend class StreamPool;

  bool bind(const char *path, uint32_t dataOffset, uint32_t frames, uint32_t channels, uint32_t version);
  bool readPages(uint32_t firstPage, uint32_t count, uint8_t *dst);
  void invalidateWindow();

  bool bound_ = false; // the window belongs to path_ / version_
  char path_[96] = {0};
  uint32_t version_ = 0;
  uint32_t dataOffset_ = 0;
  uint32_t frameBytes_ = 4;
  uint32_t frames_ = 0;

  int32_t page_ = -1; // first page of the window, -1: nothing loaded
  int32_t winLo_ = 0; // first and one past the last frame of the window
  int32_t winHi_ = 0;
  char *base_ = nullptr;
  // no window loaded: every frame is outside of it
  int32_t lowOk_ = INT32_MAX;
  int32_t highOk_ = INT32_MIN;

  const void *owner_ = nullptr;
  uint32_t generation_ = 0;
  uint32_t lastUse_ = 0;

  alignas(4) uint8_t window_[kWindowBytes] = {0};
};

class StreamPool {
public:
  // Gives `owner` (the voice) a slot for the sample at `path`. A voice that already holds a slot
  // keeps it, otherwise a free slot is taken, and if there is none the slot that was rendered
  // least recently is taken over. Its old voice notices through IsOwnedBy() and falls silent.
  // Null if the file cannot be opened.
  static StreamSlot *Acquire(const void *owner, const char *path, uint32_t dataOffset, uint32_t frames,
                             uint32_t channels);

  // The samples on the card changed (import, remove, reload, project load): open files and
  // windows are no longer trusted. The slots drop them the next time they are used.
  static void Invalidate();

  // Closes every open file, for project close
  static void Reset();
};

#endif

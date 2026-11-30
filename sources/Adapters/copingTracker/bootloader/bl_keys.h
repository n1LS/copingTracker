/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the PatchBay Boot Manager
 */

#ifndef PATCHBAY_BL_KEYS_H
#define PATCHBAY_BL_KEYS_H

#include <cstdint>

// Turns raw key scans into a debounced key state. A change of the raw keys only
// becomes visible once it has been stable for the debounce time.
class KeyDebouncer {
public:
  explicit KeyDebouncer(uint32_t debounce_ms) : debounce_ms_(debounce_ms) {
  }

  // Feed the current raw key scan. Returns the keys that became pressed with
  // this call (not the ones that are merely held).
  uint16_t update(uint16_t raw_keys, uint32_t now_ms) {
    if (raw_keys != pending_) {
      pending_ = raw_keys;
      pending_since_ms_ = now_ms;
    }
    if (pending_ == stable_ || (now_ms - pending_since_ms_) < debounce_ms_) {
      return 0;
    }
    const uint16_t previous = stable_;
    stable_ = pending_;
    return stable_ & ~previous;
  }

  // The debounced state: all keys that are currently held.
  uint16_t keys() const {
    return stable_;
  }

private:
  uint32_t debounce_ms_;
  uint16_t stable_ = 0;
  uint16_t pending_ = 0;
  uint32_t pending_since_ms_ = 0;
};

#endif // PATCHBAY_BL_KEYS_H

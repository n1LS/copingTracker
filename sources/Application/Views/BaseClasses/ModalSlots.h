/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _MODAL_SLOTS_H_
#define _MODAL_SLOTS_H_

#include <cstddef>
#include <stdint.h>

// A few slots of memory that the modal dialogs (message box, progress, wizard, command picker, ...) share, instead of
// one static slot per dialog class.
//
// A dialog can be alive next to another one: DismissModal runs the callback of a finished dialog before it destroys
// it, and the callback may open the next dialog. So there are several slots, a finished dialog keeps its slot until it
// is destroyed.
//
// - a dialog of a kind that still exists is destroyed and its slot reused (the old "one instance per class" rule)
// - else a free slot is used
// - else (should not happen) the oldest finished dialog is destroyed, or the oldest one if none is finished
//
// Nothing here knows the dialogs, they are told by the kind tag and the destroy / finished functions of the caller.
template <size_t Slots, size_t Bytes> class ModalSlots {
public:
  static constexpr size_t kAlign = alignof(std::max_align_t);

  struct Ops {
    void (*destroy)(void *object); // runs the destructor
    bool (*finished)(void *object);
  };

  // Memory for a new dialog of `kind`, it is up to the caller to construct it there. `evicted` tells that a dialog that
  // was in use had to go.
  void *Acquire(const void *kind, const Ops *ops, bool *evicted = nullptr) {
    if (evicted) {
      *evicted = false;
    }
    Slot *same = nullptr;
    Slot *free = nullptr;
    Slot *oldest = nullptr;
    Slot *oldestFinished = nullptr;
    for (Slot &s : slots_) {
      if (!s.used) {
        free = free ? free : &s;
        continue;
      }
      if (s.kind == kind) {
        same = &s;
      }
      if (!oldest || s.age < oldest->age) {
        oldest = &s;
      }
      if (s.ops->finished(s.bytes) && (!oldestFinished || s.age < oldestFinished->age)) {
        oldestFinished = &s;
      }
    }
    Slot *target = same ? same : free;
    if (!target) {
      target = oldestFinished ? oldestFinished : oldest;
      if (evicted) {
        *evicted = true;
      }
    }
    if (target->used) {
      target->ops->destroy(target->bytes);
    }
    target->used = true;
    target->kind = kind;
    target->ops = ops;
    target->age = ++clock_;
    return target->bytes;
  }

  // The dialog in `memory` is destroyed, the slot is free again.
  void Release(const void *memory) {
    for (Slot &s : slots_) {
      if (s.bytes == memory) {
        s.used = false;
        return;
      }
    }
  }

  size_t InUse() const {
    size_t count = 0;
    for (const Slot &s : slots_) {
      count += s.used ? 1 : 0;
    }
    return count;
  }

  static constexpr size_t SlotCount() {
    return Slots;
  }
  static constexpr size_t SlotBytes() {
    return Bytes;
  }

private:
  struct Slot {
    alignas(kAlign) unsigned char bytes[Bytes];
    const void *kind;
    const Ops *ops;
    uint32_t age;
    bool used;
  };

  Slot slots_[Slots] = {};
  uint32_t clock_ = 0;
};

#endif

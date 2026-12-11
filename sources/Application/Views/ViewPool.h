/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _VIEW_POOL_H_
#define _VIEW_POOL_H_

#include "Foundation/Types/ViewType.h"
#include <stddef.h>
#include <stdint.h>

// One view that lives in the pool. `parents` are the views that stay open underneath it (a view the user came from and
// returns to, with its state). VT_BOOT is the "none" marker: it is never pooled and never a parent.
struct ViewPoolEntry {
  static constexpr uint8_t kMaxParents = 2;
  ViewType type;
  uint8_t parentCount;
  ViewType parents[kMaxParents];
  size_t size; // rounded up to ViewPool::kAlign
  void *(*construct)(void *memory, void *context);
  void (*destruct)(void *object);
};

// A shared buffer for the views that are not part of editing the song. Only the views of one navigation chain exist at
// a time, a view is built when it is opened and destroyed when the user leaves it.
//
// The open views are a stack: opening a view that is already open closes the ones above it (back navigation), opening
// a new one keeps the open views that are its parents and closes everything else. So the buffer only has to be as big
// as the biggest chain of parents, see RequiredCapacity().
//
// Nothing here knows about View, it works on opaque objects through the construct / destruct functions of the table.
// A view must not be closed while its own code runs: the owner has to defer a switch that was asked for by a pooled
// view until that view has returned (see AppWindow::ApplyPendingSwitch).
class ViewPool {
public:
  static constexpr size_t kAlign = 8;
  static constexpr uint8_t kMaxDepth = 4;
  static constexpr size_t kInvalid = SIZE_MAX / 2;

  static constexpr size_t RoundUp(size_t size) {
    return (size + kAlign - 1) & ~(kAlign - 1);
  }

  // bytes of the biggest chain of views that can be open at the same time (kInvalid if the parents form a loop or a
  // chain is deeper than kMaxDepth)
  template <size_t N> static constexpr size_t RequiredCapacity(const ViewPoolEntry (&table)[N]) {
    size_t most = 0;
    for (size_t i = 0; i < N; i++) {
      const size_t bytes = chainBytes(table, N, i, 1);
      most = bytes > most ? bytes : most;
    }
    return most;
  }

  ViewPool(uint8_t *storage, size_t capacity, const ViewPoolEntry *table, size_t count, void *context)
      : storage_(storage), capacity_(capacity), table_(table), count_(count), context_(context) {
  }

  ViewPool(const ViewPool &) = delete;
  ViewPool &operator=(const ViewPool &) = delete;

  // is this a pooled view
  bool Handles(ViewType type) const {
    return find(type) != nullptr;
  }

  // The object of `type`, built if it was not open. nullptr if it does not fit (cannot happen for a table whose
  // RequiredCapacity was used for the buffer).
  void *Open(ViewType type) {
    const ViewPoolEntry *entry = find(type);
    if (!entry) {
      return nullptr;
    }
    for (uint8_t i = depth_; i > 0; i--) {
      if (open_[i - 1].entry == entry) {
        closeTo(i);
        return open_[i - 1].object;
      }
    }
    // keep everything up to the topmost parent, whatever is above it is not part of this chain
    uint8_t keep = 0;
    for (uint8_t i = depth_; i > 0 && keep == 0; i--) {
      if (isParent(*entry, open_[i - 1].entry->type)) {
        keep = i;
      }
    }
    closeTo(keep);
    if (depth_ >= kMaxDepth || used_ + entry->size > capacity_) {
      return nullptr;
    }
    void *object = entry->construct(storage_ + used_, context_);
    open_[depth_++] = {entry, object, used_};
    used_ += entry->size;
    return object;
  }

  // destroys every open view
  void Clear() {
    closeTo(0);
  }

  // is the object inside the buffer (open or not)
  bool Contains(const void *object) const {
    const uint8_t *p = static_cast<const uint8_t *>(object);
    return object != nullptr && p >= storage_ && p < storage_ + capacity_;
  }

  uint8_t Depth() const {
    return depth_;
  }
  size_t Used() const {
    return used_;
  }
  ViewType TypeAt(uint8_t index) const {
    return open_[index].entry->type;
  }

private:
  struct Open_ {
    const ViewPoolEntry *entry;
    void *object;
    size_t offset;
  };

  const ViewPoolEntry *find(ViewType type) const {
    for (size_t i = 0; i < count_; i++) {
      if (table_[i].type == type) {
        return &table_[i];
      }
    }
    return nullptr;
  }

  static bool isParent(const ViewPoolEntry &entry, ViewType type) {
    for (uint8_t i = 0; i < entry.parentCount; i++) {
      if (entry.parents[i] == type) {
        return true;
      }
    }
    return false;
  }

  // destroys the views above the first `count`, topmost first
  void closeTo(uint8_t count) {
    while (depth_ > count) {
      Open_ &top = open_[--depth_];
      top.entry->destruct(top.object);
      used_ = top.offset;
    }
  }

  static constexpr size_t chainBytes(const ViewPoolEntry *table, size_t count, size_t index, unsigned depth) {
    if (depth > kMaxDepth) {
      return kInvalid;
    }
    const ViewPoolEntry &entry = table[index];
    size_t below = 0;
    for (uint8_t p = 0; p < entry.parentCount; p++) {
      for (size_t i = 0; i < count; i++) {
        if (table[i].type == entry.parents[p]) {
          const size_t bytes = chainBytes(table, count, i, depth + 1);
          below = bytes > below ? bytes : below;
        }
      }
    }
    return below >= kInvalid ? kInvalid : below + entry.size;
  }

  uint8_t *storage_;
  size_t capacity_;
  const ViewPoolEntry *table_;
  size_t count_;
  void *context_;
  Open_ open_[kMaxDepth];
  uint8_t depth_ = 0;
  size_t used_ = 0;
};

#endif

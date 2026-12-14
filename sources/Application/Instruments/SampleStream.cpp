/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "SampleStream.h"
#include "System/Console/Trace.h"
#include <cstring>

static uint32_t useCounter = 0;
static volatile uint32_t poolVersion = 1;

static_assert((STREAM_PAGE_BYTES & (STREAM_PAGE_BYTES - 1)) == 0, "STREAM_PAGE_BYTES must be a power of two");
static_assert(STREAM_PAGE_BYTES >= 512, "STREAM_PAGE_BYTES is at least a sector");
static_assert(STREAM_VOICES >= 1, "at least one stream voice");

void StreamSlot::Touch() {
  lastUse_ = ++useCounter;
}

void StreamSlot::invalidateWindow() {
  page_ = -1;
  winLo_ = winHi_ = 0;
  base_ = nullptr;
  lowOk_ = INT32_MAX;
  highOk_ = INT32_MIN;
}

// Files that stay open for streaming, shared by all slots. Looked up by path on every read, so a file that was
// closed to make room for another one is simply opened again.
namespace {
struct OpenFile {
  char path[96] = {0};
  FileHandle file;
  uint32_t version = 0;
  uint32_t lastUse = 0;
};
OpenFile openFiles[STREAM_FILES];
} // namespace

static I_File *getFile(const char *path, uint32_t version) {
  OpenFile *free = nullptr;
  OpenFile *oldest = &openFiles[0];
  for (OpenFile &f : openFiles) {
    if (f.file && f.version != version) {
      // from before the samples changed on the card
      f.file.reset();
      f.path[0] = '\0';
    }
    if (f.file && strcmp(f.path, path) == 0) {
      f.lastUse = ++useCounter;
      return f.file.get();
    }
    if (!f.file && !free) {
      free = &f;
    }
    if (static_cast<int32_t>(f.lastUse - oldest->lastUse) < 0) {
      oldest = &f;
    }
  }

  OpenFile *entry = free ? free : oldest;
  entry->file.reset();
  entry->path[0] = '\0';
  FileHandle file = FileSystem::GetInstance()->Open(path, "r");
  if (!file) {
    Trace::Error("SampleStream: cannot open %s", path);
    return nullptr;
  }
  // lets SdFat remember that the file is one contiguous run, which makes every seek O(1)
  unsigned int bgn = 0, end = 0;
  file->ContiguousRange(&bgn, &end);

  entry->file = std::move(file);
  strncpy(entry->path, path, sizeof(entry->path) - 1);
  entry->path[sizeof(entry->path) - 1] = '\0';
  entry->version = version;
  entry->lastUse = ++useCounter;
  return entry->file.get();
}

bool StreamSlot::bind(const char *path, uint32_t dataOffset, uint32_t frames, uint32_t channels, uint32_t version) {
  const bool same = bound_ && version_ == version && strcmp(path_, path) == 0;
  if (!same) {
    invalidateWindow();
    bound_ = false;
    if (strlen(path) >= sizeof(path_)) {
      Trace::Error("SampleStream: path too long %s", path);
      return false;
    }
    // opens the file now, so a missing file is noticed when the note starts
    if (!getFile(path, version)) {
      return false;
    }
    strcpy(path_, path);
    version_ = version;
    bound_ = true;
  }
  dataOffset_ = dataOffset;
  frameBytes_ = channels * 2;
  frames_ = frames;
  return true;
}

bool StreamSlot::readPages(uint32_t firstPage, uint32_t count, uint8_t *dst) {
  I_File *file = getFile(path_, version_);
  if (!file) {
    return false;
  }
  const uint32_t bytes = count * kPageBytes;
  file->Seek(static_cast<long>(firstPage) * static_cast<long>(kPageBytes), SEEK_SET);
  const int got = file->Read(dst, static_cast<int>(bytes));
  if (got < 0) {
    return false;
  }
  if (static_cast<uint32_t>(got) < bytes) {
    // past the end of the file: silence, so the interpolation of the last frame reads zeros
    memset(dst + got, 0, bytes - static_cast<uint32_t>(got));
  }
  return true;
}

bool StreamSlot::Ensure(int32_t frame, bool reverse) {
  if (!bound_ || frames_ == 0) {
    return false;
  }
  const int32_t last = static_cast<int32_t>(frames_) - 1;
  if (frame < 0) {
    frame = 0;
  } else if (frame > last) {
    frame = last;
  }

  const int32_t margin = static_cast<int32_t>(Margin(frameBytes_ / 2));
  const int32_t needLo = frame > margin ? frame - margin : 0;
  const int32_t needHi = frame + 1 < last ? frame + 1 : last;

  if (page_ >= 0 && needLo >= winLo_ && needHi < winHi_) {
    return true;
  }

  const uint64_t loByte = static_cast<uint64_t>(dataOffset_) + static_cast<uint64_t>(needLo) * frameBytes_;
  const uint64_t hiByte =
      static_cast<uint64_t>(dataOffset_) + static_cast<uint64_t>(needHi) * frameBytes_ + frameBytes_ - 1;

  int32_t page;
  if (reverse) {
    page = static_cast<int32_t>(hiByte / kPageBytes) - 1;
    if (page < 0) {
      page = 0;
    }
  } else {
    page = static_cast<int32_t>(loByte / kPageBytes);
  }

  if (page_ >= 0 && page == page_ + 1) {
    // moved on by one page: keep the second page, read the next
    memmove(window_, window_ + kPageBytes, kPageBytes);
    if (!readPages(static_cast<uint32_t>(page) + 1, 1, window_ + kPageBytes)) {
      invalidateWindow();
      return false;
    }
  } else if (page_ >= 0 && page == page_ - 1) {
    // moved back by one page: keep the first page, read the previous
    memmove(window_ + kPageBytes, window_, kPageBytes);
    if (!readPages(static_cast<uint32_t>(page), 1, window_)) {
      invalidateWindow();
      return false;
    }
  } else if (page_ < 0 || page != page_) {
    if (!readPages(static_cast<uint32_t>(page), 2, window_)) {
      invalidateWindow();
      return false;
    }
  }

  page_ = page;
  // virtual base: frame f is at base_ + f * frameBytes_ while it is inside the window. Plain
  // integer arithmetic, the pointer itself is only dereferenced for frames inside the window.
  base_ = reinterpret_cast<char *>(reinterpret_cast<uintptr_t>(window_) + dataOffset_ -
                                   static_cast<uintptr_t>(page) * kPageBytes);

  const int64_t startByte = static_cast<int64_t>(page) * kPageBytes;
  const int64_t endByte = startByte + kWindowBytes;
  const int64_t lo = startByte <= static_cast<int64_t>(dataOffset_) ? 0 : (startByte - dataOffset_) / frameBytes_;
  int64_t hi = endByte <= static_cast<int64_t>(dataOffset_) ? 0 : (endByte - dataOffset_) / frameBytes_;
  if (hi > static_cast<int64_t>(frames_)) {
    hi = frames_;
  }
  winLo_ = static_cast<int32_t>(lo);
  winHi_ = static_cast<int32_t>(hi);
  lowOk_ = (winLo_ == 0) ? INT32_MIN : winLo_ + margin;
  highOk_ = (winHi_ >= static_cast<int32_t>(frames_)) ? INT32_MAX : winHi_ - 1;
  return true;
}

// ---------------------------------------------------------------------------------------------

static StreamSlot slots[STREAM_VOICES];

StreamSlot *StreamPool::Acquire(const void *owner, const char *path, uint32_t dataOffset, uint32_t frames,
                                uint32_t channels) {
  StreamSlot *slot = nullptr;
  for (StreamSlot &s : slots) {
    if (s.owner_ == owner) {
      slot = &s;
      break;
    }
  }
  if (!slot) {
    for (StreamSlot &s : slots) {
      if (s.owner_ == nullptr) {
        slot = &s;
        break;
      }
    }
  }
  if (!slot) {
    slot = &slots[0];
    for (StreamSlot &s : slots) {
      if (static_cast<int32_t>(s.lastUse_ - slot->lastUse_) < 0) {
        slot = &s;
      }
    }
  }

  if (slot->owner_ != owner) {
    slot->owner_ = owner;
    slot->generation_++;
  }
  if (!slot->bind(path, dataOffset, frames, channels, poolVersion)) {
    slot->owner_ = nullptr;
    slot->generation_++;
    return nullptr;
  }
  slot->Touch();
  return slot;
}

void StreamPool::Invalidate() {
  poolVersion = poolVersion + 1;
}

void StreamPool::Reset() {
  Invalidate();
  for (OpenFile &f : openFiles) {
    f.file.reset();
    f.path[0] = '\0';
  }
  for (StreamSlot &s : slots) {
    s.bound_ = false;
    s.invalidateWindow();
    s.path_[0] = '\0';
    s.owner_ = nullptr;
    s.generation_++;
  }
}

/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2018 Discodirt
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file was part of the picoTracker firmware
 * This file is part of the copingTracker firmware
 */

#ifndef _SAMPLE_EDIT_ACTION_H_
#define _SAMPLE_EDIT_ACTION_H_

#include "System/FileSystem/FileSystem.h"
#include <cstdint>

struct WavTrimResult {
  uint32_t totalFrames;
  uint32_t clampedStart;
  uint32_t clampedEnd;
  uint32_t framesKept;
  bool trimmed;
};

struct WavNormalizeResult {
  uint32_t totalFrames;
  int32_t peakBefore;
  int32_t targetPeak;
  float gainApplied;
  bool normalized;
};

// An edit of a WAV file that is done a chunk at a time, so the caller (a progress dialog) decides when each chunk
// runs and the UI stays alive in between. No UI in here: call Begin() on a subclass, then Step() until Done().
class SampleEditAction {
public:
  virtual ~SampleEditAction();

  // Process one chunk. Does nothing once Done().
  void Step();
  // Give up. Only possible while CanCancel(); the file is untouched then.
  void Cancel();

  bool Done() const {
    return done_;
  }
  bool Success() const {
    return done_ && success_;
  }
  bool Cancelled() const {
    return cancelled_;
  }
  // Cancelling is only safe until the first byte of the file is changed
  bool CanCancel() const {
    return !done_ && !destructive_;
  }
  uint8_t Percent() const {
    return percent_;
  }

protected:
  SampleEditAction() = default;
  SampleEditAction(const SampleEditAction &) = delete;
  SampleEditAction &operator=(const SampleEditAction &) = delete;

  virtual void doStep() = 0;
  // Close everything the action holds open (called when it finishes or is cancelled)
  virtual void releaseFiles();

  // Reset the state for a new run
  void reset(void *scratchBuffer, uint32_t scratchBufferSize);
  void finish(bool success);
  // percent = base + span * processed / total
  void setProgress(uint32_t processed, uint32_t total, uint8_t base = 0, uint8_t span = 100);

  FileHandle file_;
  void *scratch_ = nullptr;
  uint32_t scratchSize_ = 0;
  // set before the first write to the file
  bool destructive_ = false;

private:
  bool done_ = true; // nothing to do until Begin() succeeds
  bool success_ = false;
  bool cancelled_ = false;
  uint8_t percent_ = 0;
};

// Copies a file chunk by chunk (the working copy of a sample). The source is never touched, so it can be cancelled
// at any time; the caller removes the partial destination after a cancel or a failure.
class CopyAction : public SampleEditAction {
public:
  bool Begin(const char *srcPath, const char *dstPath, void *scratchBuffer, uint32_t scratchBufferSize);

protected:
  void doStep() override;
  void releaseFiles() override;

private:
  FileHandle source_;
  uint32_t bytesRemaining_ = 0;
  uint32_t totalBytes_ = 0;
};

// Keeps start..end (inclusive) of the sample and drops the rest
class TrimAction : public SampleEditAction {
public:
  // Opens and checks the file. False if it can not be trimmed. When the selection spans the whole sample the action
  // is Done() right away with Result().trimmed == false.
  bool Begin(const char *path, uint32_t startFrame, uint32_t endFrame, void *scratchBuffer, uint32_t scratchBufferSize);
  const WavTrimResult &Result() const {
    return result_;
  }

protected:
  void doStep() override;

private:
  WavTrimResult result_{};
  uint32_t headerDataOffset_ = 0;
  uint32_t readOffset_ = 0;
  uint32_t writeOffset_ = 0;
  uint32_t bytesRemaining_ = 0;
  uint32_t totalBytes_ = 0;
  uint32_t bytesPerFrame_ = 0;
  uint16_t numChannels_ = 0;
  uint16_t bytesPerSample_ = 0;
};

// Peak normalize: scans for the peak (first half of the progress), then scales the samples (second half)
class NormalizeAction : public SampleEditAction {
public:
  bool Begin(const char *path, void *scratchBuffer, uint32_t scratchBufferSize);
  const WavNormalizeResult &Result() const {
    return result_;
  }

protected:
  void doStep() override;

private:
  enum class Phase { Scan, Apply };

  void scanChunk();
  void applyChunk();
  void finishScan();

  WavNormalizeResult result_{};
  Phase phase_ = Phase::Scan;
  uint32_t dataOffset_ = 0;
  uint32_t dataChunkSize_ = 0;
  uint32_t usableChunk_ = 0;
  uint32_t readOffset_ = 0;
  uint32_t bytesRemaining_ = 0;
  uint16_t bitsPerSample_ = 0;
  int32_t peak_ = 0;
  uint32_t gainQ16_ = 0;
  int32_t minValue_ = 0;
  int32_t maxValue_ = 0;
};

// Finds the silences of a sample in memory (16 bit, interleaved) and turns them into slice points: slice 0 is the
// start of the sample, every other slice starts where the sound comes back after a silence. Read only, so it can be
// cancelled at any time. Leading silence stays part of the first slice.
class SilenceSliceAction : public SampleEditAction {
public:
  static constexpr uint32_t MaxPoints = 16;

  // maxPoints (<= MaxPoints) is how many slice points are kept, the rest that is found is only counted.
  // The samples must stay valid until the action is Done().
  bool Begin(const int16_t *samples, uint32_t frames, uint32_t channels, uint32_t sampleRate, uint32_t maxPoints);

  // The slice points that are kept, ascending, the first one is 0
  uint32_t PointCount() const {
    return pointCount_;
  }
  uint32_t Point(uint32_t i) const {
    return points_[i];
  }
  // How many slices there are in the sample, can be more than PointCount()
  uint32_t FoundCount() const {
    return foundCount_;
  }

protected:
  void doStep() override;

private:
  void addPoint(uint32_t frame);

  const int16_t *samples_ = nullptr;
  uint32_t frames_ = 0;
  uint32_t channels_ = 1;
  uint32_t windowFrames_ = 1;
  uint32_t minSilentWindows_ = 1;
  uint32_t maxPoints_ = 0;
  uint32_t nextFrame_ = 0;
  uint32_t windowPeak_ = 0;
  uint32_t windowFill_ = 0;
  uint32_t silentWindows_ = 0;
  bool heardSound_ = false;
  uint32_t points_[MaxPoints] = {};
  uint32_t pointCount_ = 0;
  uint32_t foundCount_ = 0;
};

#endif // _SAMPLE_EDIT_ACTION_H_

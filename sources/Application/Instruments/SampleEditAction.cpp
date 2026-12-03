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

#include "SampleEditAction.h"
#include "System/Console/Trace.h"
#include "WavHeader.h"
#include <algorithm>

SampleEditAction::~SampleEditAction() {
}

void SampleEditAction::releaseFiles() {
  file_.reset();
}

void SampleEditAction::reset(void *scratchBuffer, uint32_t scratchBufferSize) {
  releaseFiles();
  scratch_ = scratchBuffer;
  scratchSize_ = scratchBufferSize;
  destructive_ = false;
  done_ = false;
  success_ = false;
  cancelled_ = false;
  percent_ = 0;
}

void SampleEditAction::Step() {
  if (done_) {
    return;
  }
  doStep();
}

void SampleEditAction::Cancel() {
  if (!CanCancel()) {
    return;
  }
  cancelled_ = true;
  finish(false);
}

void SampleEditAction::finish(bool success) {
  // close the files so they can be read again right away
  releaseFiles();
  done_ = true;
  success_ = success;
  if (success) {
    percent_ = 100;
  }
}

void SampleEditAction::setProgress(uint32_t processed, uint32_t total, uint8_t base, uint8_t span) {
  if (total == 0u) {
    return;
  }
  const uint64_t done = processed >= total ? total : processed;
  percent_ = static_cast<uint8_t>(base + (done * span) / total);
}

// ---------------------------------------------------------------------------------------------------------------
// Copy
// ---------------------------------------------------------------------------------------------------------------

void CopyAction::releaseFiles() {
  SampleEditAction::releaseFiles();
  source_.reset();
}

bool CopyAction::Begin(const char *srcPath, const char *dstPath, void *scratchBuffer, uint32_t scratchBufferSize) {
  reset(scratchBuffer, scratchBufferSize);
  bytesRemaining_ = 0;
  totalBytes_ = 0;

  auto fail = [this]() {
    finish(false);
    return false;
  };

  if (!srcPath || !dstPath || !scratchBuffer || scratchBufferSize == 0) {
    Trace::Error("CopyAction: invalid arguments");
    return fail();
  }

  auto fs = FileSystem::GetInstance();
  if (!fs) {
    Trace::Error("CopyAction: FileSystem unavailable");
    return fail();
  }

  source_ = fs->Open(srcPath, "r");
  if (!source_) {
    Trace::Error("CopyAction: Failed to open %s", srcPath);
    return fail();
  }
  source_->Seek(0, SEEK_END);
  const long size = source_->Tell();
  source_->Seek(0, SEEK_SET);
  if (size < 0) {
    Trace::Error("CopyAction: Failed to get the size of %s", srcPath);
    return fail();
  }

  file_ = fs->Open(dstPath, "wb");
  if (!file_) {
    Trace::Error("CopyAction: Failed to create %s", dstPath);
    return fail();
  }

  totalBytes_ = static_cast<uint32_t>(size);
  bytesRemaining_ = totalBytes_;
  if (totalBytes_ == 0) {
    finish(true);
  }
  return true;
}

void CopyAction::doStep() {
  const uint32_t chunkSize = std::min<uint32_t>(bytesRemaining_, scratchSize_);
  const int bytesRead = source_->Read(scratch_, chunkSize);
  if (bytesRead <= 0) {
    Trace::Error("CopyAction: Failed reading the source");
    finish(false);
    return;
  }
  if (file_->Write(scratch_, 1, bytesRead) != bytesRead) {
    Trace::Error("CopyAction: Failed writing the copy");
    finish(false);
    return;
  }

  bytesRemaining_ -= static_cast<uint32_t>(bytesRead);
  setProgress(totalBytes_ - bytesRemaining_, totalBytes_, 0, 99);

  if (bytesRemaining_ == 0) {
    file_->Sync();
    finish(true);
  }
}

// ---------------------------------------------------------------------------------------------------------------
// Trim
// ---------------------------------------------------------------------------------------------------------------

bool TrimAction::Begin(const char *path, uint32_t startFrame, uint32_t endFrame, void *scratchBuffer,
                       uint32_t scratchBufferSize) {
  reset(scratchBuffer, scratchBufferSize);
  result_ = {0, 0, 0, 0, false};

  auto fail = [this]() {
    finish(false);
    return false;
  };

  if (!path) {
    Trace::Error("TrimAction: null path");
    return fail();
  }
  if (!scratchBuffer || scratchBufferSize == 0) {
    Trace::Error("TrimAction: invalid scratch buffer");
    return fail();
  }
  if (endFrame < startFrame) {
    Trace::Error("TrimAction: Trim range invalid (%u < %u)", endFrame, startFrame);
    return fail();
  }

  auto fs = FileSystem::GetInstance();
  if (!fs) {
    Trace::Error("TrimAction: FileSystem unavailable");
    return fail();
  }

  file_ = fs->Open(path, "r+");
  if (!file_) {
    Trace::Error("TrimAction: Failed to open %s for trimming", path);
    return fail();
  }

  auto headerInfo = WavHeaderWriter::ReadHeader(file_.get());
  if (!headerInfo) {
    Trace::Error("TrimAction: Failed to parse WAV header from %s", path);
    return fail();
  }

  numChannels_ = headerInfo->numChannels;
  bytesPerSample_ = headerInfo->bytesPerSample;
  const uint16_t bitsPerSample = headerInfo->bitsPerSample;
  const uint32_t dataChunkSize = headerInfo->dataChunkSize;

  if (numChannels_ == 0 || bitsPerSample == 0) {
    Trace::Error("TrimAction: Unsupported WAV format (channels=%u, bits=%u) in %s", numChannels_, bitsPerSample, path);
    return fail();
  }

  bytesPerFrame_ = numChannels_ * bytesPerSample_;
  if (bytesPerFrame_ == 0) {
    Trace::Error("TrimAction: Invalid bytes per frame for %s", path);
    return fail();
  }

  const uint32_t totalFrames = dataChunkSize / bytesPerFrame_;
  if (totalFrames == 0) {
    Trace::Error("TrimAction: Sample has no audio frames in %s", path);
    return fail();
  }

  uint32_t clampedStart = std::min(startFrame, totalFrames - 1);
  const uint32_t clampedEnd = std::min(endFrame, totalFrames - 1);
  if (clampedStart > clampedEnd) {
    clampedStart = clampedEnd;
  }

  const uint32_t framesToKeep = clampedEnd - clampedStart + 1;

  result_.totalFrames = totalFrames;
  result_.clampedStart = clampedStart;
  result_.clampedEnd = clampedEnd;
  result_.framesKept = framesToKeep;

  if (clampedStart == 0 && framesToKeep == totalFrames) {
    Trace::Log("SAMPLEEDIT", "Trim skipped because selection spans entire sample");
    finish(true);
    return true;
  }

  headerDataOffset_ = headerInfo->dataOffset;
  readOffset_ = headerDataOffset_ + clampedStart * bytesPerFrame_;
  writeOffset_ = headerDataOffset_;
  totalBytes_ = framesToKeep * bytesPerFrame_;
  bytesRemaining_ = totalBytes_;
  return true;
}

void TrimAction::doStep() {
  if (bytesRemaining_ > 0) {
    const uint32_t chunkSize = std::min<uint32_t>(bytesRemaining_, scratchSize_);

    file_->Seek(readOffset_, SEEK_SET);
    const int bytesRead = file_->Read(scratch_, chunkSize);
    if (bytesRead <= 0) {
      Trace::Error("TrimAction: Failed reading sample data during trim");
      finish(false);
      return;
    }

    destructive_ = true;
    file_->Seek(writeOffset_, SEEK_SET);
    const int bytesWritten = file_->Write(scratch_, 1, bytesRead);
    if (bytesWritten != bytesRead) {
      Trace::Error("TrimAction: Failed writing trimmed data");
      finish(false);
      return;
    }

    readOffset_ += bytesRead;
    writeOffset_ += bytesRead;
    bytesRemaining_ -= static_cast<uint32_t>(bytesRead);
    // keep the last percent for the header update below
    setProgress(totalBytes_ - bytesRemaining_, totalBytes_, 0, 99);
    return;
  }

  file_->Seek(headerDataOffset_ + totalBytes_, SEEK_SET);
  if (!WavHeaderWriter::UpdateFileSize(file_.get(), result_.framesKept, numChannels_, bytesPerSample_)) {
    Trace::Error("TrimAction: Failed updating WAV header after trim");
    finish(false);
    return;
  }

  result_.trimmed = true;
  finish(true);
}

// ---------------------------------------------------------------------------------------------------------------
// Normalize
// ---------------------------------------------------------------------------------------------------------------

bool NormalizeAction::Begin(const char *path, void *scratchBuffer, uint32_t scratchBufferSize) {
  reset(scratchBuffer, scratchBufferSize);
  result_ = {
      .totalFrames = 0,
      .peakBefore = 0,
      .targetPeak = 0,
      .gainApplied = 1.0f,
      .normalized = false,
  };
  phase_ = Phase::Scan;
  peak_ = 0;

  auto fail = [this]() {
    finish(false);
    return false;
  };

  if (!path) {
    Trace::Error("NormalizeAction: null path");
    return fail();
  }
  if (!scratchBuffer || scratchBufferSize == 0) {
    Trace::Error("NormalizeAction: invalid scratch buffer");
    return fail();
  }

  auto fs = FileSystem::GetInstance();
  if (!fs) {
    Trace::Error("NormalizeAction: FileSystem unavailable");
    return fail();
  }

  file_ = fs->Open(path, "r+");
  if (!file_) {
    Trace::Error("NormalizeAction: Failed to open %s for normalization", path);
    return fail();
  }

  auto headerInfo = WavHeaderWriter::ReadHeader(file_.get());
  if (!headerInfo) {
    Trace::Error("NormalizeAction: Failed to parse WAV header from %s", path);
    return fail();
  }

  const uint16_t numChannels = headerInfo->numChannels;
  const uint16_t bytesPerSample = headerInfo->bytesPerSample;
  bitsPerSample_ = headerInfo->bitsPerSample;
  dataChunkSize_ = headerInfo->dataChunkSize;
  dataOffset_ = headerInfo->dataOffset;

  if (numChannels == 0 || numChannels > 2 || bytesPerSample == 0 || dataChunkSize_ == 0) {
    Trace::Error("NormalizeAction: Unsupported WAV format for normalization: %s", path);
    return fail();
  }

  const uint32_t bytesPerFrame = numChannels * bytesPerSample;
  if (scratchBufferSize < bytesPerFrame) {
    Trace::Error("NormalizeAction: Scratch buffer too small (%u) for frame size %u", scratchBufferSize, bytesPerFrame);
    return fail();
  }

  result_.totalFrames = dataChunkSize_ / bytesPerFrame;
  const uint32_t fullScalePeak = (bitsPerSample_ == 8) ? 127U : 32767U;
  result_.targetPeak = static_cast<int32_t>(fullScalePeak);

  if (result_.totalFrames == 0) {
    Trace::Error("NormalizeAction: Sample has no audio frames in %s", path);
    return fail();
  }

  usableChunk_ = (scratchBufferSize / bytesPerFrame) * bytesPerFrame;
  if (usableChunk_ == 0) {
    usableChunk_ = bytesPerFrame;
  }

  minValue_ = bitsPerSample_ == 8 ? -128 : -32768;
  maxValue_ = bitsPerSample_ == 8 ? 127 : 32767;
  readOffset_ = dataOffset_;
  bytesRemaining_ = dataChunkSize_;
  return true;
}

void NormalizeAction::doStep() {
  if (phase_ == Phase::Scan) {
    scanChunk();
  } else {
    applyChunk();
  }
}

void NormalizeAction::scanChunk() {
  const uint32_t chunkSize = std::min<uint32_t>(bytesRemaining_, usableChunk_);

  file_->Seek(readOffset_, SEEK_SET);
  const int bytesRead = file_->Read(scratch_, chunkSize);
  if (bytesRead != static_cast<int>(chunkSize)) {
    Trace::Error("NormalizeAction: Failed reading sample data during normalization");
    finish(false);
    return;
  }

  if (bitsPerSample_ == 8) {
    const uint8_t *samples = static_cast<const uint8_t *>(scratch_);
    for (int i = 0; i < bytesRead; ++i) {
      const int32_t centered = static_cast<int32_t>(samples[i]) - 128;
      const int32_t absValue = centered < 0 ? -centered : centered;
      if (absValue > peak_) {
        peak_ = absValue;
      }
    }
  } else {
    const int16_t *samples = static_cast<const int16_t *>(scratch_);
    const int32_t sampleCount = bytesRead / sizeof(int16_t);
    for (int i = 0; i < sampleCount; ++i) {
      // we need magnitude so need positive value
      int32_t sample = static_cast<int32_t>(samples[i]);
      sample = (sample < 0) ? -sample : sample;
      if (sample > peak_) {
        peak_ = sample;
      }
    }
  }

  readOffset_ += static_cast<uint32_t>(bytesRead);
  bytesRemaining_ -= static_cast<uint32_t>(bytesRead);
  setProgress(dataChunkSize_ - bytesRemaining_, dataChunkSize_, 0, 50);

  if (bytesRemaining_ == 0) {
    finishScan();
  }
}

void NormalizeAction::finishScan() {
  result_.peakBefore = peak_;
  if (peak_ <= 0) {
    Trace::Log("SAMPLEEDIT", "Normalize skipped due to zero detected peak");
    finish(true);
    return;
  }

  const uint32_t fullScalePeak = static_cast<uint32_t>(result_.targetPeak);
  if (static_cast<uint32_t>(peak_) >= fullScalePeak) {
    Trace::Log("SAMPLEEDIT", "Normalize skipped because peak already at or above full scale");
    finish(true);
    return;
  }

  // `gainQ16` is the gain needed to normalize, in Q16 fixed point (multiplied by 2^16) to keep precision for
  // fractional gains. The full scale peak is widened to 64 bit before the shift to prevent an overflow.
  gainQ16_ = static_cast<uint32_t>((static_cast<uint64_t>(fullScalePeak) << 16) / static_cast<uint32_t>(peak_));

  phase_ = Phase::Apply;
  readOffset_ = dataOffset_;
  bytesRemaining_ = dataChunkSize_;
}

void NormalizeAction::applyChunk() {
  const uint32_t chunkSize = std::min<uint32_t>(bytesRemaining_, usableChunk_);

  file_->Seek(readOffset_, SEEK_SET);
  const int bytesRead = file_->Read(scratch_, chunkSize);
  if (bytesRead != static_cast<int>(chunkSize)) {
    Trace::Error("NormalizeAction: Failed reading sample data during normalization");
    finish(false);
    return;
  }

  auto scale = [this](int32_t value) {
    int64_t scaled = static_cast<int64_t>(value) * gainQ16_;
    scaled += scaled >= 0 ? 0x8000 : -0x8000;
    scaled >>= 16;
    if (scaled > maxValue_) {
      scaled = maxValue_;
    } else if (scaled < minValue_) {
      scaled = minValue_;
    }
    return static_cast<int32_t>(scaled);
  };

  if (bitsPerSample_ == 8) {
    uint8_t *samples = static_cast<uint8_t *>(scratch_);
    for (int i = 0; i < bytesRead; ++i) {
      samples[i] = static_cast<uint8_t>(scale(static_cast<int32_t>(samples[i]) - 128) + 128);
    }
  } else {
    int16_t *samples = static_cast<int16_t *>(scratch_);
    const int sampleCount = bytesRead / sizeof(int16_t);
    for (int i = 0; i < sampleCount; ++i) {
      samples[i] = static_cast<int16_t>(scale(static_cast<int32_t>(samples[i])));
    }
  }

  destructive_ = true;
  file_->Seek(readOffset_, SEEK_SET);
  const int bytesWritten = file_->Write(scratch_, 1, bytesRead);
  if (bytesWritten != bytesRead) {
    Trace::Error("NormalizeAction: Failed writing normalized data");
    finish(false);
    return;
  }

  readOffset_ += static_cast<uint32_t>(bytesRead);
  bytesRemaining_ -= static_cast<uint32_t>(bytesRead);
  setProgress(dataChunkSize_ - bytesRemaining_, dataChunkSize_, 50, 49);

  if (bytesRemaining_ == 0) {
    file_->Sync();
    result_.normalized = true;
    result_.gainApplied = static_cast<float>(gainQ16_) / static_cast<float>(1u << 16);
    Trace::Log("SAMPLEEDIT", "Normalized with gain factor %.3f (peak=%d target=%d)", result_.gainApplied,
               result_.peakBefore, result_.targetPeak);
    finish(true);
  }
}

// ---------------------------------------------------------------------------------------------------------------
// Silence slicing
// ---------------------------------------------------------------------------------------------------------------

// The sample is looked at in windows, a window is silent when its peak stays below the threshold (about -50 dB), and
// a silence counts from a minimum length on. Fixed values, there is nothing to tune in the UI.
static constexpr uint32_t kSilenceWindowMs = 5;
static constexpr uint32_t kSilenceMinMs = 30;
static constexpr uint32_t kSilenceThreshold = 100;
static constexpr uint32_t kSilenceFramesPerStep = 4096;

bool SilenceSliceAction::Begin(const int16_t *samples, uint32_t frames, uint32_t channels, uint32_t sampleRate,
                               uint32_t maxPoints) {
  reset(nullptr, 0);
  pointCount_ = 0;
  foundCount_ = 0;
  if (!samples || frames == 0 || channels == 0 || maxPoints == 0 || sampleRate == 0) {
    Trace::Error("SilenceSliceAction: invalid arguments");
    finish(false);
    return false;
  }
  samples_ = samples;
  frames_ = frames;
  channels_ = channels;
  maxPoints_ = std::min(maxPoints, MaxPoints);
  windowFrames_ =
      std::max<uint32_t>(1, static_cast<uint32_t>((static_cast<uint64_t>(sampleRate) * kSilenceWindowMs) / 1000));
  minSilentWindows_ = std::max<uint32_t>(1, (kSilenceMinMs + kSilenceWindowMs - 1) / kSilenceWindowMs);
  nextFrame_ = 0;
  windowPeak_ = 0;
  windowFill_ = 0;
  silentWindows_ = 0;
  heardSound_ = false;
  addPoint(0);
  return true;
}

void SilenceSliceAction::addPoint(uint32_t frame) {
  foundCount_++;
  if (pointCount_ < maxPoints_) {
    points_[pointCount_++] = frame;
  }
}

void SilenceSliceAction::doStep() {
  const uint32_t end = std::min(frames_, nextFrame_ + kSilenceFramesPerStep);
  while (nextFrame_ < end) {
    for (uint32_t c = 0; c < channels_; ++c) {
      const int32_t v = samples_[static_cast<size_t>(nextFrame_) * channels_ + c];
      const uint32_t a = static_cast<uint32_t>(v < 0 ? -v : v);
      windowPeak_ = std::max(windowPeak_, a);
    }
    ++nextFrame_;
    ++windowFill_;
    if (windowFill_ == windowFrames_) {
      const uint32_t windowStart = nextFrame_ - windowFill_;
      if (windowPeak_ < kSilenceThreshold) {
        ++silentWindows_;
      } else {
        // the sound is back: a slice starts here when the silence before it was long enough
        if (heardSound_ && silentWindows_ >= minSilentWindows_) {
          addPoint(windowStart);
        }
        heardSound_ = true;
        silentWindows_ = 0;
      }
      windowPeak_ = 0;
      windowFill_ = 0;
    }
  }
  setProgress(nextFrame_, frames_);
  if (nextFrame_ >= frames_) {
    finish(true);
  }
}

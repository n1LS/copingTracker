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

#include "WavFileWriter.h"
#include "System/Console/Trace.h"
#include "System/System/System.h"
#include "WavHeader.h"
#include "config/AudioConstants.h"
#include <algorithm>
#include <cstring>
#include <limits>

int16_t WavFileWriter::buffer_[MAX_SAMPLE_COUNT * 2];

WavFileWriter::WavFileWriter() : sampleCount_(0) {
}

WavFileWriter::WavFileWriter(const char *path) : sampleCount_(0) {
  Open(path);
}

bool WavFileWriter::Open(const char *path) {
  Close();
  sampleCount_ = 0;
  file_ = FileSystem::GetInstance()->Open(path, "wb");
  if (!file_) {
    return false;
  }
  // Use WavHeaderWriter to write the header
  if (!WavHeaderWriter::WriteHeader(file_.get(), SAMPLE_RATE_HZ, 2, 16)) {
    Trace::Log("WAVWRITER", "Failed to write WAV header");
    file_.reset();
    return false;
  }
  return true;
}

bool WavFileWriter::IsOpen() const {
  return static_cast<bool>(file_);
}

WavFileWriter::~WavFileWriter() {
  Close();
}

void WavFileWriter::AddBuffer(fixed *bufferIn, int size) {

  if (!file_)
    return;

  int16_t *s = buffer_;
  fixed *p = bufferIn;

  fixed v;
  fixed f_32767 = i2fp(32767);
  fixed f_m32768 = i2fp(-32768);

  for (int i = 0; i < size * 2; i++) {
    // Left
    v = *p++;
    if (v > f_32767) {
      v = f_32767;
    } else if (v < f_m32768) {
      v = f_m32768;
    }
    *s++ = int16_t(fp2i(v));
  };
  file_->Write(buffer_, 2, size * 2);
  sampleCount_ += size;
}

void WavFileWriter::Close() {

  if (!file_)
    return;

  // Use WavHeaderWriter to update file size
  if (!WavHeaderWriter::UpdateFileSize(file_.get(), sampleCount_)) {
    Trace::Log("WAVWRITER", "Failed to update WAV header");
  }

  file_.reset();
}

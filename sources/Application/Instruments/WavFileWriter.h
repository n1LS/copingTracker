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

#ifndef _WAV_FILE_WRITER_H_
#define _WAV_FILE_WRITER_H_

#include "Application/Utils/fixed.h"
#include "Services/Audio/AudioDriver.h"
#include "System/FileSystem/FileSystem.h"
#include <cstddef>
#include <cstdint>

class WavFileWriter {
public:
  WavFileWriter();
  WavFileWriter(const char *path);
  ~WavFileWriter();
  bool Open(const char *path);
  bool IsOpen() const;
  void AddBuffer(fixed *, int size); // size in samples
  void Close();

private:
  int sampleCount_;
  // Buffer in AXI RAM since it has to be reachable by DMA perif
  __attribute__((aligned(32))) static int16_t buffer_[MAX_SAMPLE_COUNT * 2];
  FileHandle file_;
};
#endif

/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "HostAudio.h"
#include "HostAudioDriver.h"
#include "Services/Audio/AudioOutDriver.h"
#include "config/AudioConstants.h"

HostAudio::HostAudio(AudioSettings &hints) : Audio(hints) {
}

HostAudio::~HostAudio() {
}

void HostAudio::Init() {
  AudioSettings audioSettings;
  audioSettings.bufferSize_ = 1024;
  audioSettings.preBufferCount_ = 2;

  alignas(HostAudioDriver) static char audioDriver[sizeof(HostAudioDriver)];
  HostAudioDriver *drv = new (audioDriver) HostAudioDriver(audioSettings);

  alignas(AudioOutDriver) static char audioOutDriver[sizeof(AudioOutDriver)];
  AudioOutDriver *out = new (audioOutDriver) AudioOutDriver(*drv);

  AddOutput(*out);

  if (!drv->Init()) {
    return;
  }

  if (!drv->Start()) {
    return;
  }
}

int HostAudio::GetSampleRate() {
  // Build time constant rather than the opened device's rate: this used to
  // return 0 before Init(), which fed a divide by zero into SyncMaster and
  // the sample playback. InitDriver() refuses to start on a rate mismatch.
  return SAMPLE_RATE_HZ;
}

void HostAudio::Close() {
  AudioOutDriver *out = static_cast<AudioOutDriver *>(GetFirstOutput());
  out->Close();
}
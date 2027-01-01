/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

// HostAudio of the browser build: Host/audio/HostAudio.cpp with the single threaded driver

#include "HostAudio.h"
#include "Services/Audio/AudioOutDriver.h"
#include "WebAudioDriver.h"
#include "config/AudioConstants.h"

HostAudio::HostAudio(AudioSettings &hints) : Audio(hints) {
}

HostAudio::~HostAudio() {
}

void HostAudio::Init() {
  AudioSettings audioSettings;
  audioSettings.bufferSize_ = WebAudioDriver::FRAGMENT_SAMPLES;
  audioSettings.preBufferCount_ = 2;

  alignas(WebAudioDriver) static char audioDriver[sizeof(WebAudioDriver)];
  WebAudioDriver *drv = new (audioDriver) WebAudioDriver(audioSettings);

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
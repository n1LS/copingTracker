/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "WebAudioDriver.h"
#include "System/Console/Trace.h"
#include "config/AudioConstants.h"
#include <algorithm>
#include <cstring>

AudioBufferData WebAudioDriver::staticPool_[POOL_SIZE];

WebAudioDriver::WebAudioDriver(AudioSettings &settings) : AudioDriver(settings, staticPool_, POOL_SIZE), device_id_(0) {
}

WebAudioDriver::~WebAudioDriver() {
  CloseDriver();
}

bool WebAudioDriver::InitDriver() {
  // called again for every loaded project. The device is kept, a new one would be a new AudioContext, which the
  // browser may suspend until the next user gesture.
  if (device_id_ != 0) {
    return true;
  }

  SDL_AudioSpec desired;
  SDL_zero(desired);
  desired.freq = SAMPLE_RATE_HZ;
  desired.format = AUDIO_S16;
  desired.channels = 2;
  desired.samples = FRAGMENT_SAMPLES;
  desired.callback = SDLAudioCallback;
  desired.userdata = this;

  // allowed_changes = 0: SDL converts to the rate of the AudioContext (often 48 kHz), the engine keeps its own
  SDL_AudioSpec obtained;
  device_id_ = SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained, 0);
  if (device_id_ == 0) {
    Trace::Error("Audio device failed: %s", SDL_GetError());
    return false;
  }

  start_time_ = std::chrono::steady_clock::now();
  return true;
}

void WebAudioDriver::CloseDriver() {
  if (device_id_ != 0) {
    SDL_CloseAudioDevice(device_id_);
    device_id_ = 0;
  }
}

bool WebAudioDriver::StartDriver() {
  if (device_id_ == 0) {
    return false;
  }
  SDL_PauseAudioDevice(device_id_, 0);
  return true;
}

void WebAudioDriver::StopDriver() {
  if (device_id_ != 0) {
    SDL_PauseAudioDevice(device_id_, 1);
  }
}

int WebAudioDriver::GetPlayedBufferPercentage() {
  // nothing is queued with a callback device, same result as on the Host
  return device_id_ == 0 ? 0 : 100;
}

int WebAudioDriver::GetSampleRate() {
  return SAMPLE_RATE_HZ;
}

double WebAudioDriver::GetStreamTime() {
  auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_time_);
  return duration.count() / 1000.0;
}

void WebAudioDriver::SDLAudioCallback(void *userdata, uint8_t *stream, int len) {
  static_cast<WebAudioDriver *>(userdata)->FillAudioBuffer(stream, len);
}

void WebAudioDriver::FillAudioBuffer(uint8_t *stream, int len) {
  memset(stream, 0, len);

  int remaining = len;
  while (remaining > 0) {
    if (!hasData()) {
      // one tick and one block, the same pair as in HostAudioDriver::ProducerLoop()
      onAudioBufferTick();
      OnNewBufferNeeded();
      if (!hasData()) {
        break; // nobody renders, the rest stays silent
      }
    }

    AudioBufferData *buf = &pool_[poolPlayPosition_];
    const int toCopy = buf->empty_ ? 0 : std::min(buf->size_, remaining);
    memcpy(stream, buf->buffer_ + buf->readOffset_, toCopy);
    stream += toCopy;
    remaining -= toCopy;
    buf->readOffset_ += toCopy;
    buf->size_ -= toCopy;

    if (buf->empty_ || buf->size_ <= 0) {
      buf->empty_ = true;
      buf->readOffset_ = 0;
      poolPlayPosition_ = (poolPlayPosition_ + 1) % POOL_SIZE;
      if (poolPlayPosition_ == poolQueuePosition_) {
        hasData_ = false;
      }
    }
  }
}

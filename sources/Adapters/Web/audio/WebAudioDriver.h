/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#pragma once

#include "Services/Audio/AudioDriver.h"
#include <SDL2/SDL.h>
#include <chrono>

// The single threaded counterpart of HostAudioDriver: there is no render thread, the SDL audio callback (which runs on
// the main thread of the browser, between two frames) renders as many blocks as it needs.
class WebAudioDriver : public AudioDriver {
public:
  // headroom for a main thread that is busy with a frame, 46 ms at 44.1 kHz
  static constexpr int FRAGMENT_SAMPLES = 2048;

  WebAudioDriver(AudioSettings &settings);
  virtual ~WebAudioDriver();

  virtual bool InitDriver() override;
  virtual void CloseDriver() override;
  virtual bool StartDriver() override;
  virtual void StopDriver() override;

  virtual int GetSampleRate() override;

  virtual bool Interlaced() override {
    return true;
  }
  virtual int GetPlayedBufferPercentage() override;
  virtual double GetStreamTime() override;

private:
  static void SDLAudioCallback(void *userdata, uint8_t *stream, int len);
  void FillAudioBuffer(uint8_t *stream, int len);

  SDL_AudioDeviceID device_id_;
  std::chrono::steady_clock::time_point start_time_;

  // one block is rendered at a time and played right away
  static constexpr int POOL_SIZE = 2;
  static AudioBufferData staticPool_[POOL_SIZE];
};

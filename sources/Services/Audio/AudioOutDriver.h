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

#ifndef _AUDIO_OUT_DRIVER_H_
#define _AUDIO_OUT_DRIVER_H_

#include "Application/Instruments/WavFileWriter.h"
#include "AudioDriver.h"
#include "AudioOut.h"
#include "Externals/etl/include/etl/string.h"
#include "Foundation/Observable.h"
#include "config/StringLimits.h"

class AudioDriver;

class AudioOutDriver : public AudioOut, protected I_Observer {
public:
  AudioOutDriver(AudioDriver &);
  virtual ~AudioOutDriver();

  virtual bool Init();
  virtual void Close();
  virtual bool Start();
  virtual void Stop();
  void SetAudioActive(bool active) override;

  int BeginBlock() override;
  void RenderSegment(int samples) override;
  void EndBlock() override;

  virtual stereosample GetLastPeakLevels();

  virtual int GetPlayedBufferPercentage();

  AudioDriver *GetDriver();

  virtual etl::string<STRING_AUDIO_API_MAX> GetAudioAPI();
  virtual etl::string<STRING_AUDIO_DEVICE_MAX> GetAudioDevice();
  virtual int GetAudioBufferSize();
  virtual int GetAudioRequestedBufferSize();
  virtual int GetAudioPreBufferCount();
  virtual double GetStreamTime();

protected:
  virtual void Update(Observable &o, I_ObservableData *d);

  void clipToMix();

private:
  AudioDriver *driver_;
  bool hasSound_ = false;
  stereosample lastPeakVolume_ = 0;

#ifdef __PICO__
  __attribute__((section(".DTCMRAM")))
#endif
  __attribute__((aligned(32))) static fixed primarySoundBuffer_[MIX_BUFFER_SIZE];
#ifdef __PICO__
  __attribute__((section(".DTCMRAM")))
#endif
  __attribute__((aligned(32))) static int16_t mixBuffer_[MIX_BUFFER_SIZE];
  // samples of the current block rendered so far
  int sampleCount_ = 0;
  // where the rendered samples of the block start, they sit at the end of the
  // buffer while the tape is slowed down
  int blockOffset_ = 0;
};
#endif

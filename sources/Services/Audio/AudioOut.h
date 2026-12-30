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

#ifndef _AUDIO_OUT_H_
#define _AUDIO_OUT_H_

#include "Application/Instruments/WavFileWriter.h"
#include "AudioMixer.h"
#include "Externals/etl/include/etl/string.h"
#include "Foundation/Observable.h"
#include "TapeSpeed.h"
#include "config/StringLimits.h"

class AudioDriver;

#define MIX_BUFFER_SIZE (MAX_SAMPLE_COUNT * 2)

class AudioOut : public AudioMixer, public Observable {
public:
  AudioOut();
  virtual ~AudioOut();
  virtual bool Init() = 0;
  virtual void Close() = 0;
  virtual bool Start() = 0;
  virtual void Stop() = 0;
  virtual void SetAudioActive(bool active) {
  }

  //       virtual void SetMasterVolume(int vol)=0 ;

  // One block of audio is rendered in segments, so a sequencer tick can fall
  // between two samples of it: BeginBlock() returns the samples to render (fewer
  // than MAX_SAMPLE_COUNT while the tape slows down), then RenderSegment() as
  // often as needed until they are rendered, then EndBlock() stretches them to
  // the block length (tape) and hands the block to the driver.
  virtual int BeginBlock() = 0;
  virtual void RenderSegment(int samples) = 0;
  virtual void EndBlock() = 0;

  virtual int GetPlayedBufferPercentage() = 0;

  virtual etl::string<STRING_AUDIO_API_MAX> GetAudioAPI() = 0;
  virtual etl::string<STRING_AUDIO_DEVICE_MAX> GetAudioDevice() = 0;
  virtual int GetAudioBufferSize() = 0;
  virtual int GetAudioRequestedBufferSize() = 0;
  virtual int GetAudioPreBufferCount() = 0;

  virtual double GetStreamTime() = 0;

  // speed of the whole engine (TAP command), only touched with the mixer locked
  TapeSpeed &GetTapeSpeed() {
    return tape_;
  }

protected:
  TapeSpeed tape_;
};
#endif

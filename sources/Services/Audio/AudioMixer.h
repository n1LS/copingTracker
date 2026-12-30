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

#ifndef _AUDIO_MIXER_H_
#define _AUDIO_MIXER_H_

#include "Application/Instruments/WavFileWriter.h"
#include "AudioModule.h"
#include "Externals/etl/include/etl/string.h"
#include "Externals/etl/include/etl/vector.h"
#include "Services/Audio/AudioDriver.h" // for MAX_SAMPLE_COUNT
#include "config/StringLimits.h"

class AudioMixer : public AudioModule {
public:
  AudioMixer(const char *name);
  virtual ~AudioMixer();
  virtual bool Render(fixed *buffer, int samplecount);
  void SetFileRenderer(const char *path);
  void EnableRendering(bool enable);
  void SetVolume(fixed volume);
  void SetName(etl::string<12> name) {
    name_ = name;
  };

  // Peak level of the last AUDIO_BLOCK_SAMPLES samples rendered. A mixer renders
  // in segments of any length, so the peak is collected until a block's worth
  // of samples went through and then published. Reading does not change
  // anything, any number of views can read it.
  stereosample GetMixerLevels() {
    return (stereosample)levelL_ << 16 | (stereosample)levelR_;
  }
  void AddModule(AudioModule &module);
  void RemoveModule(AudioModule &module);
  void ClearModules();

protected:
  // Called with the summed input of all modules, before the mixer's volume is
  // applied. Only called when any module delivered data.
  virtual void PreFader(fixed *buffer, int samplecount) {};

  // Writes a rendered buffer to the render file, if rendering is on. A mixer
  // that sets deferFileWrite_ does not write in Render() but calls this itself
  // once the buffer is final (the output, after the tape slowdown).
  void writeFile(fixed *buffer, int samplecount);
  bool deferFileWrite_ = false;

private:
  bool enableRendering_;
  etl::string<STRING_AUDIO_RENDER_PATH_MAX> renderPath_;
  WavFileWriter writer_;
  fixed volume_;
  etl::string<12> name_;
  static constexpr size_t MaxModules = 10;
  etl::vector<AudioModule *, MaxModules> modules_;

  // peak level (integer sample domain): collected for the current window,
  // published as level when the window is complete
  uint16_t windowPeakL_ = 0;
  uint16_t windowPeakR_ = 0;
  int windowSamples_ = 0;
  volatile uint16_t levelL_ = 0;
  volatile uint16_t levelR_ = 0;

#ifdef __PICO__
  __attribute__((section(".DTCMRAM")))
#endif
  __attribute__((aligned(32))) static fixed renderBuffer_[MAX_SAMPLE_COUNT * 2];
};
#endif

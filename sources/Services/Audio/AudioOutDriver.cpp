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

#include "AudioOutDriver.h"
#include "System/Console/n_assert.h"
#include "System/System/System.h"

fixed AudioOutDriver::primarySoundBuffer_[MIX_BUFFER_SIZE];
int16_t AudioOutDriver::mixBuffer_[MIX_BUFFER_SIZE];

AudioOutDriver::AudioOutDriver(AudioDriver &driver) {
  driver_ = &driver;
  driver.AddObserver(*this);
  // the song render file gets the block after the tape slowdown, see EndBlock()
  deferFileWrite_ = true;
}

AudioOutDriver::~AudioOutDriver() {
  driver_->RemoveObserver(*this);
  delete driver_;
}

bool AudioOutDriver::Init() {
  return driver_->Init();
}

void AudioOutDriver::Close() {
  driver_->Close();
}

bool AudioOutDriver::Start() {
  sampleCount_ = 0;
  return driver_->Start();
}

void AudioOutDriver::Stop() {
  SetAudioActive(false);
  driver_->Stop();
}

void AudioOutDriver::SetAudioActive(bool active) {
  driver_->OnAudioActive(active);
}

stereosample AudioOutDriver::GetLastPeakLevels() {
  return lastPeakVolume_;
}

int AudioOutDriver::BeginBlock() {
  sampleCount_ = 0;
  hasSound_ = false;
  int samples = tape_.BeginBlock(MAX_SAMPLE_COUNT);
  blockOffset_ = MAX_SAMPLE_COUNT - samples;
  return samples;
}

void AudioOutDriver::RenderSegment(int samples) {
  NAssert(blockOffset_ + sampleCount_ + samples <= MAX_SAMPLE_COUNT);
  fixed *dst = primarySoundBuffer_ + (blockOffset_ + sampleCount_) * 2;
  if (AudioMixer::Render(dst, samples)) {
    hasSound_ = true;
  } else {
    // a mixer without data leaves its buffer untouched
    memset(dst, 0, samples * 2 * sizeof(fixed));
  }
  sampleCount_ += samples;
}

void AudioOutDriver::EndBlock() {
  if (tape_.IsActive()) {
    // the slowed down engine samples are stretched over the whole block
    tape_.Process(primarySoundBuffer_, MAX_SAMPLE_COUNT);
    sampleCount_ = MAX_SAMPLE_COUNT;
    hasSound_ = true;
  } else {
    tape_.Process(primarySoundBuffer_, sampleCount_);
  }
  // song render: the file gets what is heard, with the tape slowdown. A segment
  // without data was cleared in RenderSegment(), so the buffer is complete.
  writeFile(primarySoundBuffer_, sampleCount_);
  clipToMix();
  driver_->AddBuffer(mixBuffer_, sampleCount_);
}

void AudioOutDriver::Update(Observable &o, I_ObservableData *d) {
  SetChanged();
  NotifyObservers(d);
}

void AudioOutDriver::clipToMix() {

  bool interlaced = driver_->Interlaced();

  if (!hasSound_) {
    memset(mixBuffer_, 0, sampleCount_ * 2 * sizeof(uint16_t));
  } else {
    int16_t *s1 = mixBuffer_;
    int16_t *s2 = (interlaced) ? s1 + 1 : s1 + sampleCount_;
    int offset = (interlaced) ? 2 : 1;

    fixed *p = primarySoundBuffer_;

    fixed v;
    fixed f_32767 = i2fp(32767);
    fixed f_m32768 = i2fp(-32768);

    int16_t peakL = 0;
    int16_t peakR = 0;

    for (int i = 0; i < sampleCount_; i++) {
      // Left
      v = *p++;
      int iVal = fp2i(v);
      *s1 = int16_t(iVal);
      s1 += offset;
      if (iVal >= peakL) {
        peakL = iVal;
      }

      // Right
      v = *p++;
      iVal = fp2i(v);
      *s2 = int16_t(iVal);
      s2 += offset;
      if (iVal >= peakR) {
        peakR = iVal;
      }
    };
    lastPeakVolume_ = peakL << 16;
    lastPeakVolume_ += peakR;
  }
}

int AudioOutDriver::GetPlayedBufferPercentage() {
  return driver_->GetPlayedBufferPercentage();
}

AudioDriver *AudioOutDriver::GetDriver() {
  return driver_;
}

etl::string<STRING_AUDIO_API_MAX> AudioOutDriver::GetAudioAPI() {
  AudioSettings as = driver_->GetAudioSettings();
  return as.audioAPI_;
}

etl::string<STRING_AUDIO_DEVICE_MAX> AudioOutDriver::GetAudioDevice() {
  AudioSettings as = driver_->GetAudioSettings();
  return as.audioDevice_;
}
int AudioOutDriver::GetAudioBufferSize() {
  AudioSettings as = driver_->GetAudioSettings();
  return as.bufferSize_;
}

int AudioOutDriver::GetAudioRequestedBufferSize() {
  AudioSettings as = driver_->GetAudioSettings();
  return as.bufferSize_;
}

int AudioOutDriver::GetAudioPreBufferCount() {
  AudioSettings as = driver_->GetAudioSettings();
  return as.preBufferCount_;
}
double AudioOutDriver::GetStreamTime() {
  return driver_->GetStreamTime();
}

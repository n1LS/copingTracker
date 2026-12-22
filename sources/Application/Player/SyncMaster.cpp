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

#include "SyncMaster.h"
#include "Services/Audio/Audio.h"
#include "config/AudioConstants.h"
#include <math.h>

SyncMaster::SyncMaster() {
  tableRatio_ = 1;
  // until SetTempo() is called: 120 BPM
  tempo_ = 120;
  playSampleCount_ = 60.0f * SAMPLE_RATE_F * 2.0f / tempo_ / 8.0f / float(AUDIO_SLICES_PER_STEP);
  tickSampleCount_ = playSampleCount_;
  samplesToSlice_ = 0.0f;
  sliceStart_ = false;
}

void SyncMaster::Start() {
  currentSlice_ = 0;
  beatCount_ = 0;
}

void SyncMaster::Stop() {};

void SyncMaster::SetTempo(int tempo) {
  tempo_ = tempo;
  int driverRate = Audio::GetInstance()->GetSampleRate();
  playSampleCount_ = 60.0f * driverRate * 2.0f / tempo_ / 8.0f / float(AUDIO_SLICES_PER_STEP);
  tickSampleCount_ = 60.0f * driverRate * 2.0f / tempo_ / 8.0f / float(AUDIO_SLICES_PER_STEP) * tableRatio_;
}

int SyncMaster::GetTempo() {
  return tempo_;
}

void SyncMaster::NextSlice() {
  currentSlice_ = (currentSlice_ + 1) % AUDIO_SLICES_PER_STEP;
  if (currentSlice_ == 0) {
    beatCount_++;
  };
}

bool SyncMaster::MajorSlice() {
  return currentSlice_ == 0;
}

bool SyncMaster::TableSlice() {
  int tableTick = currentSlice_ % (AUDIO_SLICES_PER_STEP / 6 * tableRatio_);
  return tableTick == 0;
}

bool SyncMaster::MidiSlice() {
  int midiTick = currentSlice_ % (AUDIO_SLICES_PER_STEP / 6);
  return midiTick == 0;
}

// Returns the number of samples per play slice

float SyncMaster::GetPlaySampleCount() {
  return playSampleCount_;
}

bool SyncMaster::SliceDue() const {
  return samplesToSlice_ <= 0.0f;
}

void SyncMaster::BeginSlice() {
  samplesToSlice_ += (playSampleCount_ >= 1.0f) ? playSampleCount_ : 1.0f;
  sliceStart_ = true;
}

int SyncMaster::SegmentLength(int maxSamples) const {
  int n = (int)ceilf(samplesToSlice_);
  if (n < 1) {
    n = 1;
  }
  return (n < maxSamples) ? n : maxSamples;
}

void SyncMaster::EndSegment(int samples) {
  samplesToSlice_ -= (float)samples;
  sliceStart_ = false;
}

bool SyncMaster::TableTick() {
  return sliceStart_ && TableSlice();
}

// Returns the number of sample per tick
float SyncMaster::GetTickSampleCount() {
  return tickSampleCount_;
}

// xx samples per tick
// xx/driverRate seconds
// xx/driverRate*1000 msecs

float SyncMaster::GetTickTime() {
  return 60.0f * 2.0f / tempo_ / 8.0f / AUDIO_SLICES_PER_STEP * 1000.0f;
}

void SyncMaster::SetTableRatio(int ratio) {
  tableRatio_ = ratio;
}

int SyncMaster::GetTableRatio() {
  return tableRatio_;
}

unsigned int SyncMaster::GetBeatCount() {
  return beatCount_;
}
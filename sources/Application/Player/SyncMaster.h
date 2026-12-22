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

#ifndef _SYNC_MASTER_H_
#define _SYNC_MASTER_H_

#include "Foundation/T_Singleton.h"

// Provide basic functionalities to compute various
// setting regarding tempo, buffer sizes, ticks

class SyncMaster : public T_Singleton<SyncMaster> {
public:
  SyncMaster();
  void Start();
  void Stop();
  void SetTempo(int tempo);
  int GetTempo();
  void NextSlice();
  bool MajorSlice();
  bool TableSlice();
  bool MidiSlice();
  float GetPlaySampleCount();

  // Sample accurate slice scheduling. The engine renders fixed size blocks, a
  // slice (the sequencer tick) starts every GetPlaySampleCount() samples
  // wherever that falls inside a block. Used by the audio thread only:
  //   if (SliceDue()) { notify the sequencer; BeginSlice(); }
  //   n = SegmentLength(samplesLeftInBlock); render n samples; EndSegment(n);
  bool SliceDue() const;
  // call after the sequencer ran for the due slice, schedules the next one
  void BeginSlice();
  // samples to render before the next slice is due, 1..maxSamples
  int SegmentLength(int maxSamples) const;
  void EndSegment(int samples);
  // true when a table tick falls on the segment that is being rendered, i.e.
  // only for the first segment of a slice
  bool TableTick();
  float GetTickSampleCount();
  int GetTableRatio();
  void SetTableRatio(int ratio);
  unsigned int GetBeatCount();
  float GetTickTime();

private:
  int tempo_;
  int currentSlice_;
  int tableRatio_;
  unsigned int beatCount_;
  float playSampleCount_;
  float tickSampleCount_;
  // samples until the next slice is due, <= 0 when due. Carries the fractional
  // part so the slices keep their exact average length at any tempo
  float samplesToSlice_;
  bool sliceStart_;
};
#endif

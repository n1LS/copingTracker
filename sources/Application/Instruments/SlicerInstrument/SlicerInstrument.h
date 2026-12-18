/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#pragma once

#include "Application/Instruments/GMBank.h"
#include "Application/Instruments/SampleVariable.h"
#include "Application/Instruments/SampledInstrument.h"
#include "Application/Instruments/SoundSource.h"
#include "Externals/etl/include/etl/array.h"
#include "Foundation/Observable.h"
#include "Foundation/Variables/WatchedVariable.h"
#include <cstdint>

// Bits/values packed into SampleEntry::flags. The low nibble stores the raw
// SampleInstrumentLoopMode value so that loop/one-shot state can round-trip
// losslessly through a SampleEntry; higher bits are reserved for future use.
enum SampleEntryFlags : uint16_t {
  SEF_LOOP_MODE_MASK = 0x000F,
};

class SlicerInstrument;

// Hooks the slice points of the slicer into the variable handling. The slice points are an array and not a value a
// Variable can hold, so this variable has no value of its own. It makes the generic variable code (reset,
// "is modified", clone) cover the slice points, and it is not persisted, the instrument saves them as "slices".
class SlicePointsVariable : public Variable {
public:
  explicit SlicePointsVariable(SlicerInstrument &instrument);
  virtual void CopyFrom(Variable &other) override;
  virtual void Reset() override;
  virtual bool IsModified() override;
  virtual bool IsPersistent() override {
    return false;
  }

private:
  SlicerInstrument &instrument_;
};

// One sample of the sample pool, played whole or cut into up to 16 slices that are played by the notes from
// SliceNoteBase on. The playback comes from SampledInstrument.
class SlicerInstrument : public SampledInstrument, public I_Observer {
  friend class SlicePointsVariable;

public:
  SlicerInstrument();
  virtual ~SlicerInstrument();

  virtual InstrumentType GetType() override {
    return IT_SLICER;
  }

  etl::ivector<Variable *> *Variables() override {
    return &variables_;
  }

  // I_Instrument implementation
  virtual bool Init() override;
  virtual bool IsInitialized() override;
  virtual bool IsEmpty() override;
  virtual bool IsTransposable() override;
  virtual void Purge() override;

  void noteDisplay(uint8_t note, char (&out)[4]) override;
  void noteDisplayCondensed(uint8_t note, char (&line1)[3], char (&line2)[3]) override;

  virtual etl::string<MAX_INSTRUMENT_NAME_LENGTH> GetDisplayName() override;
  etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> GetSampleFileName();

  virtual void SaveContent(JsonWriter &writer) override;
  virtual bool RestoreKey(JsonReader &reader) override;

  // SampledInstrument
  virtual bool UsesSample(int index) override;
  virtual void OnSampleRemoved(int removedIndex) override;

  static constexpr size_t MaxSlices = 16;
  static constexpr unsigned char SliceNoteBase = 48;

  uint32_t GetSlicePoint(size_t index) const;
  void SetSlicePoint(size_t index, uint32_t start);
  void ClearSlices();
  // Clears the slice points from an index on, they are undefined (0) again, the ones before stay
  void ClearSlicesFrom(size_t index);
  bool HasSlicesForPlayback() const;
  bool HasSlicesForWarning() const;
  bool IsSliceDefined(size_t index) const;
  bool ShouldDisplaySliceForNote(uint8_t midinote) const;
  bool GetSliceNoteRange(uint8_t &first, uint8_t &last) const;

  // I_Observer
  virtual void Update(Observable &o, I_ObservableData *d) override;

  void AssignSample(int i);
  int GetSampleIndex();
  int GetSampleSize(int channel = -1);
  float GetLengthInSec();

protected:
  virtual bool hasSource() override {
    return source_ != nullptr;
  }
  virtual bool resolveZone(uint8_t note, sampled_zone_t &zone) override;
  virtual void prepareStart() override;
  virtual int interpolation() override {
    return interpolation_.GetInt();
  }

private:
  void updateInstrumentData(bool search);

  // Common playback-relevant state initialization, shared by the WAV import
  // path and any future sample-bank (e.g. cTSB) loading path. Sets the
  // instrument's root note/fine tune/loop point/loop-mode variables and
  // resolves the sample pointer from sampleStorageBase + entry.pcmOffset.
  // Deliberately does not touch source_/the playback engine: rendering
  // continues to go through the existing SoundSource (source_) interface.
  void initFromSampleEntry(const SampleEntry *entry, const void *sampleStorageBase);

  bool isSliceIndexActive(size_t index) const;
  bool shouldUseSlice(unsigned char midinote, size_t &sliceIndex, uint32_t sampleSize) const;
  uint32_t computeSliceStart(size_t index, uint32_t sampleSize) const;
  uint32_t computeSliceEnd(size_t index, uint32_t sampleSize) const;
  bool hasAnySliceValue() const;
  void clampSlicePoints(uint32_t sampleSize);

  SoundSource *source_;
  bool dirty_;

  SampleVariable sample_;
  Variable interpolation_;
  Variable rootNote_;
  Variable fineTune_;
  WatchedVariable start_;
  Variable loopMode_;
  WatchedVariable loopStart_;
  WatchedVariable loopEnd_;
  Variable attack_;
  Variable decay_;
  Variable sustain_;
  Variable release_;
  // a clone copies it after the sample, which clamps the slice points: keep it after the sample in the list
  SlicePointsVariable slicePointsVar_;
  // TODO (democloid): evaluate if this should be in DTCMRAM
  etl::array<uint32_t, MaxSlices> slicePoints_;

  // Resolved PCM pointer/length from the most recent SampleEntry
  // initialization (sampleStorageBase + entry.pcmOffset). Not yet consumed by
  // the rendering engine (which still reads via source_); kept here so a
  // future cTSB-backed SoundSource can be wired up without further changes to
  // this initialization path.
  const int16_t *sampleData_;
  uint32_t sampleLength_;

  // base variables (5) + sample, interpolation, root note, fine tune, start, loop mode, loop start, end,
  // slice points, attack, decay, sustain, release
  etl::vector<Variable *, 18> variables_;
};

// the instrument as a slicer, nullptr for the other types
static inline SlicerInstrument *AsSlicer(I_Instrument *instrument) {
  return (instrument && instrument->GetType() == IT_SLICER) ? static_cast<SlicerInstrument *>(instrument) : nullptr;
}

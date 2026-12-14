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

#ifndef _SAMPLE_INSTRUMENT_H_
#define _SAMPLE_INSTRUMENT_H_

#include "Application/Model/Song.h"
#include "Application/Persistency/PersistenceConstants.h"
#include "Externals/etl/include/etl/array.h"
#include "Foundation/Observable.h"
#include "Foundation/Types/Types.h"
#include "Foundation/Variables/WatchedVariable.h"
#include "GMBank.h"
#include "GMBankSource.h"
#include "I_Instrument.h"
#include "SRPUpdaters.h"
#include "SampleRenderingParams.h"
#include "SampleVariable.h"
#include "SoundSource.h"

// Bits/values packed into SampleEntry::flags. The low nibble stores the raw
// SampleInstrumentLoopMode value so that loop/one-shot state can round-trip
// losslessly through a SampleEntry; higher bits are reserved for future use.
enum SampleEntryFlags : uint16_t {
  SEF_LOOP_MODE_MASK = 0x000F,
};

enum SampleInstrumentLoopMode { SILM_ONESHOT = 0, SILM_LOOP, SILM_LOOP_PINGPONG, SILM_OSC, SILM_LOOPSYNC, SILM_LAST };

#define NO_SAMPLE (-1)
#define NO_GM_INSTRUMENT (-1)

class SampleInstrument;

// Hooks the slice points of a SampleInstrument into the variable handling. The slice points are an array and not a
// value a Variable can hold, so this variable has no value of its own. It makes the generic variable code (reset,
// "is modified", clone) cover the slice points, and it is not persisted, the instrument saves them as "slices".
class SlicePointsVariable : public Variable {
public:
  explicit SlicePointsVariable(SampleInstrument &instrument);
  virtual void CopyFrom(Variable &other) override;
  virtual void Reset() override;
  virtual bool IsModified() override;
  virtual bool IsPersistent() override {
    return false;
  }

private:
  SampleInstrument &instrument_;
};

class SampleInstrument : public I_Instrument, I_Observer {
  friend class SlicePointsVariable;

public:
  SampleInstrument();
  virtual ~SampleInstrument();
  // I_Instrument implementation
  virtual bool Init();
  virtual void InitVoice(int channel) override;
  virtual bool Start(int channel, unsigned char note, uint8_t volume, bool retriggertrigger = true);
  virtual void Stop(int channel);

  virtual void SetStepVolume(int channel, uint8_t volume);
  virtual void ApplyPan(int channel, uint8_t pan);

  virtual bool Render(int channel, fixed *buffer, int size, bool updateTick);
  virtual bool IsInitialized();
  virtual bool IsEmpty();

  virtual InstrumentType GetType() {
    return IT_SAMPLE;
  };
  virtual void ProcessCommand(int channel, Token token, uint16_t value);
  virtual bool SupportsCommand(Token token) override;
  virtual int GetTable();
  virtual bool GetTableAutomation();
  virtual bool HasTableState() {
    return true;
  }
  virtual void GetTableState(TableSaveState &state);
  virtual void SetTableState(TableSaveState &state);
  etl::ivector<Variable *> *Variables() {
    return &variables_;
  };

  void noteDisplay(uint8_t note, char (&out)[4]) override;
  void noteDisplayCondensed(uint8_t note, char (&line1)[3], char (&line2)[3]) override;

  bool IsMulti();

  // Engine playback  start callback

  virtual void OnStart();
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
  virtual void Update(Observable &o, I_ObservableData *d);
  // Additional
  void AssignSample(int i);
  int GetSampleIndex();
  int GetVolume();
  void SetVolume(int);
  int GetSampleSize(int channel = -1);
  float GetLengthInSec();

  virtual etl::string<MAX_INSTRUMENT_NAME_LENGTH> GetUserSetName();
  virtual etl::string<MAX_INSTRUMENT_NAME_LENGTH> GetDisplayName() override;
  virtual etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> GetSampleFileName();

  static void EnableDownsamplingLegacy();
  virtual void SaveContent(JsonWriter &writer) override;
  virtual bool RestoreKey(JsonReader &reader) override;
  void Purge();

  virtual bool IsTransposable() override;

protected:
  void updateInstrumentData(bool search);
  void doTickUpdate(int channel);
  void doKRateUpdate(int channel);

  // Common playback-relevant state initialization, shared by the WAV import
  // path and any future sample-bank (e.g. cTSB) loading path. Sets the
  // instrument's root note/fine tune/loop point/loop-mode variables and
  // resolves the sample pointer from sampleStorageBase + entry.pcmOffset.
  // Deliberately does not touch source_/the playback engine: rendering
  // continues to go through the existing SoundSource (source_) interface.
  void initFromSampleEntry(const SampleEntry *entry, const void *sampleStorageBase);

private:
  etl::vector<Variable *, 26> variables_;

  SoundSource *source_;

  // Per-channel sample voice state now lives in the shared I_Instrument voice
  // pool (see I_Instrument.h): access via voices_[channel].sample so it no
  // longer occupies its own .DTCMRAM static array.
  bool running_;
  bool dirty_;
  TableSaveState tableState_;

  SampleVariable sample_;
  Variable interpolation_;
  Variable crush_;
  Variable drive_;
  Variable downsample_;
  Variable rootNote_;
  Variable fineTune_;
  Variable cutoff_;
  Variable reso_;
  Variable filterMix_;
  Variable filterMode_;
  WatchedVariable start_;
  Variable loopMode_;
  WatchedVariable loopStart_;
  WatchedVariable loopEnd_;
  Variable attack_;
  Variable decay_;
  Variable sustain_;
  Variable release_;
  // GM bank instrument index (0..kGMInstrumentCount-1), NO_GM_INSTRUMENT
  // (-1) when this instrument isn't playing from the GM bank. Only
  // meaningful while sample_ == NO_SAMPLE; see updateInstrumentData().
  Variable gmInstrument_;
  // keep this the last variable, a clone copies it after the sample, which clamps the slice points
  SlicePointsVariable slicePointsVar_;
  // Adapts the flash-resident GM bank PCM data to the SoundSource interface
  // (see GMBankSource.h). Used as source_ instead of a SamplePool-backed
  // source when gmInstrument_ selects a GM patch.
  GMBankSource gmBankSource_;
  // TODO (democloid): evaluate if this should be in DTCMRAM
  etl::array<uint32_t, MaxSlices> slicePoints_;

  // Resolved PCM pointer/length from the most recent SampleEntry
  // initialization (sampleStorageBase + entry.pcmOffset). Not yet consumed by
  // the rendering engine (which still reads via source_); kept here so a
  // future cTSB-backed SoundSource can be wired up without further changes to
  // this initialization path.
  const int16_t *sampleData_;
  uint32_t sampleLength_;

  static bool useDirtyDownsampling_;
  bool isSliceIndexActive(size_t index) const;
  bool shouldUseSlice(unsigned char midinote, size_t &sliceIndex, uint32_t sampleSize) const;
  uint32_t computeSliceStart(size_t index, uint32_t sampleSize) const;
  uint32_t computeSliceEnd(size_t index, uint32_t sampleSize) const;
  bool hasAnySliceValue() const;
  void clampSlicePoints(uint32_t sampleSize);
};
#endif

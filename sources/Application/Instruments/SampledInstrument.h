/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _SAMPLED_INSTRUMENT_H_
#define _SAMPLED_INSTRUMENT_H_

#include "Application/Model/Song.h"
#include "Application/Persistency/PersistenceConstants.h"
#include "Externals/etl/include/etl/string.h"
#include "Foundation/Types/Types.h"
#include "I_Instrument.h"
#include "SampledEngine.h"

#define NO_SAMPLE (-1)
#define NO_GM_INSTRUMENT (-1)

// the loop mode option lists of the variables and the saved slots
extern const char *const SampledLoopModeNames[SILM_LAST];

// What the instrument types that play samples (Slicer, Rompler) share: the playback through the sampled engine
// (SampledEngine.h), the commands and the table state. The derived class decides what a note plays
// (resolveZone()) and owns the samples.
class SampledInstrument : public I_Instrument {

public:
  // the list lives in the derived class, which adds the variables to it
  SampledInstrument(etl::ivector<Variable *> *list);
  virtual ~SampledInstrument();

  // I_Instrument implementation
  virtual bool Init() override;
  virtual int GetTable() override;
  virtual bool GetTableAutomation() override;
  virtual bool HasTableState() override {
    return true;
  }
  virtual void GetTableState(TableSaveState &state) override;
  virtual void SetTableState(TableSaveState &state) override;

  // Engine playback start callback
  virtual void OnStart() override;

  virtual void InitVoice(int channel) override;
  virtual bool Start(int channel, unsigned char note, uint8_t volume, bool retrigger = true) override;
  virtual void Stop(int channel) override;
  virtual void SetStepVolume(int channel, uint8_t volume) override;
  virtual void ApplyPan(int channel, uint8_t pan) override;
  virtual bool Render(int channel, fixed *buffer, int size, bool updateTick) override;
  virtual bool SupportsCommand(Token token) override;
  virtual void ProcessCommand(int channel, Token token, uint16_t value) override;

  // The samples of the sample pool the instrument plays: for purging and when a sample is removed from the pool
  virtual bool UsesSample(int index) = 0;
  virtual void OnSampleRemoved(int removedIndex) = 0;

  // the GM instrument of a "rompler" saved before the Slicer / Rompler split, NO_GM_INSTRUMENT if it had none (or
  // was saved after the split)
  int LegacyGMInstrument() const {
    return legacyGMInstrument_;
  }

protected:
  virtual bool RestoreUnknownVariable(JsonReader &reader) override;

  // anything to play at all
  virtual bool hasSource() = 0;
  // what a note plays, false keeps the note silent
  virtual bool resolveZone(uint8_t note, sampled_zone_t &zone) = 0;
  // called before a note starts, a sample that changed while the instrument was running is picked up here
  virtual void prepareStart() {
  }
  // 0 linear, 1 nearest neighbour
  virtual int interpolation() {
    return 0;
  }

  bool running_;
  TableSaveState tableState_;
  int16_t legacyGMInstrument_;
};

// the instrument as a sample based one (Slicer or Rompler), nullptr for the other types
static inline SampledInstrument *AsSampleBased(I_Instrument *instrument) {
  return (instrument && IsSampleBasedType(instrument->GetType())) ? static_cast<SampledInstrument *>(instrument)
                                                                  : nullptr;
}
#endif

/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#pragma once

#include "Application/Instruments/I_Instrument.h"
#include "Application/Model/Song.h"
#include "Application/Persistency/PersistenceConstants.h"
#include "ChiptuneEngine.h"
#include "System/Console/Trace.h"
#include <cstdint>

class ChiptuneInstrument : public I_Instrument {

public:
  ChiptuneInstrument();
  virtual ~ChiptuneInstrument() {};

  virtual bool SupportsCommand(Token token) override;

  virtual bool Init() {
    return true;
  }

  virtual bool IsInitialized() {
    return true;
  }

  virtual bool IsEmpty() {
    return false;
  }

  virtual InstrumentType GetType() {
    return IT_CHIPTUNE;
  }

  // Start & stop the instument
  virtual void InitVoice(int channel) override;
  virtual bool Start(int channel, unsigned char note, uint8_t volume, bool retrigger = true);
  virtual void Stop(int channel);

  virtual void OnStart() {
  }
  virtual void Purge() {
  }

  virtual void SetStepVolume(int channel, uint8_t volume);
  virtual void ApplyPan(int channel, uint8_t pan);

  // size refers to the number of samples
  // should always fill interleaved stereo / 16bit
  virtual bool Render(int channel, fixed *buffer, int size, bool updateTick);
  virtual void ProcessCommand(int channel, Token token, uint16_t value);

  virtual void GetTableState(TableSaveState &state) {
  }
  virtual void SetTableState(TableSaveState &state) {
  }

  virtual int GetTable() {
    return table_.GetInt();
  }

  virtual bool GetTableAutomation() {
    return 0;
  }

  etl::ivector<Variable *> *Variables() {
    return &variables_;
  }

  void setChannel(uint8_t channel);

private:
  etl::vector<Variable *, 16> variables_;

  Variable vArpSpeed_;
  Variable vAttack_;
  Variable vBurst_;
  Variable vDecay_;
  Variable vLength_;
  Variable vSweepAmount_;
  Variable vSweepTime_;
  Variable vTranspose_;
  Variable vVibratoDelay_;
  Variable vVibratoDepth_;
  Variable vWaveform_;

  void RunCommand(int channel);
  void CommandInitArp(int channel, uint16_t value);
  InstrumentParameters getInstrumentParameters();
};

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

#ifndef _NONE_INSTRUMENT_H_
#define _NONE_INSTRUMENT_H_

#include "Application/Model/Song.h"
#include "Application/Persistency/PersistenceConstants.h"
#include "I_Instrument.h"

class NoneInstrument : public I_Instrument {

public:
  NoneInstrument();
  virtual ~NoneInstrument();

  virtual bool Init();

  // Start & stop the instument
  virtual void InitVoice(int channel) override;
  virtual bool Start(int channel, unsigned char note, uint8_t volume, bool retrigger = true);
  virtual void Stop(int channel);

  // size refers to the number of samples
  // should always fill interleaved stereo / 16bit
  virtual bool Render(int channel, fixed *buffer, int size, bool updateTick);
  virtual void ProcessCommand(int channel, Token token, uint16_t value);
  virtual bool SupportsCommand(Token token) override;

  virtual bool IsInitialized();

  virtual void SetStepVolume(int channel, uint8_t volume) {
  }

  virtual bool IsEmpty() {
    return true;
  };

  virtual InstrumentType GetType() {
    return IT_NONE;
  };

  virtual void OnStart();

  virtual void Purge() {
  }

  virtual int GetTable();
  virtual bool GetTableAutomation();
  virtual void GetTableState(TableSaveState &state);
  virtual void SetTableState(TableSaveState &state);
  etl::ivector<Variable *> *Variables() {
    return &variables_;
  };

private:
  etl::vector<Variable *, 5> variables_;
};
#endif
/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2018 Discodirt
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _STACK_INSTRUMENT_H_
#define _STACK_INSTRUMENT_H_

#include "Application/Instruments/I_Instrument.h"
#include "StackEngine.h"

class StackInstrument : public I_Instrument {

public:
  StackInstrument();
  virtual ~StackInstrument();

  // Start & stop the instument
  virtual void InitVoice(int channel) override;
  virtual bool Start(int channel, unsigned char note, uint8_t volume, bool retrigger = true);
  virtual void Stop(int channel);

  virtual void SetStepVolume(int channel, uint8_t volume);
  virtual void ApplyPan(int channel, uint8_t pan);

  // size refers to the number of samples
  // should always fill interleaved stereo / 16bit
  virtual bool Render(int channel, fixed *buffer, int size, bool updateTick);
  virtual void ProcessCommand(int channel, Token token, uint16_t value);

  virtual InstrumentType GetType() {
    return IT_STACK;
  }

  etl::ivector<Variable *> *Variables() {
    return &variables_;
  }

  virtual bool Init() {
    return true;
  }

  virtual bool IsInitialized() {
    return true;
  }

  virtual bool IsEmpty() {
    return false;
  }

  void SetChannel(int i);
  void SendProgramChange(int channel, int program);
  void SendProgramChangeWithNote(int channel, int program);

  virtual bool SupportsCommand(Token token) override;

  virtual void OnStart() {
  }
  virtual void Purge() {
  }

  virtual void GetTableState(TableSaveState &state) {
  }
  virtual void SetTableState(TableSaveState &state) {
  }

  virtual int GetTable() {
    return table_.GetInt();
  }

  virtual bool GetTableAutomation() {
    return tableAutomation_.GetBool();
  }

private:
  stack_parameters_t getInstrumentParameters();

  etl::vector<Variable *, 15> variables_;

  Variable spread_;
  Variable wave_;
  Variable transpose_;
  Variable attack_;
  Variable decay_;
  Variable sustain_;
  Variable release_;
  Variable brightness_;
  Variable glide_;
  Variable chord_;
};

#endif

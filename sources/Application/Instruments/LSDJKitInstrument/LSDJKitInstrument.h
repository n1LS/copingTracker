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
#include "LSDJKitEngine.h"
#include "System/Console/Trace.h"
#include <cstdint>

// two kits of 15 samples each, encoded as note = kit1Sample * 15 + kit2Sample
#define LSDJKIT_HIGHEST_NOTE 225
#define NO_KIT -1

class LSDJKitInstrument : public I_Instrument {

public:
  LSDJKitInstrument();
  virtual ~LSDJKitInstrument() {};

  virtual bool Init() {
    return true;
  }
  virtual bool IsInitialized() {
    return true;
  };
  virtual bool IsEmpty() {
    return false;
  };

  virtual bool SupportsCommand(Token token) override;

  virtual InstrumentType GetType() {
    return IT_LSDJKIT;
  }

  virtual bool IsTransposable() override {
    return false;
  }

  virtual uint8_t GetHighestNote() override {
    return LSDJKIT_HIGHEST_NOTE;
  }

  // Start & stop the instument
  virtual void InitVoice(int channel) override;
  virtual bool Start(int channel, unsigned char note, uint8_t volume, bool retrigger = true);
  virtual void Stop(int channel);

  virtual void OnStart() {};
  virtual void Purge() {};

  virtual void SetStepVolume(int channel, uint8_t volume);
  virtual void ApplyPan(int channel, uint8_t pan);

  // size refers to the number of samples
  // should always fill interleaved stereo / 16bit
  virtual bool Render(int channel, fixed *buffer, int size, bool updateTick);
  virtual void ProcessCommand(int channel, Token token, uint16_t value);

  virtual int GetTable() {
    return 0;
  }
  virtual bool GetTableAutomation() {
    return false;
  }
  virtual void GetTableState(TableSaveState &state) {};
  virtual void SetTableState(TableSaveState &state) {};
  etl::ivector<Variable *> *Variables() {
    return &variables_;
  }

  void setChannel(uint8_t channel);

  void noteDisplay(uint8_t note, char (&out)[4]) override;
  void noteDisplayCondensed(uint8_t note, char (&line1)[3], char (&line2)[3]) override;
  void focusedNoteDisplay(uint8_t note, char (&line)[12]);

  virtual bool AffectNote(uint8_t *note, int sign, bool small) override {
    uint8_t n1 = *note % 15;
    uint8_t n2 = *note / 15;

    if (small) {
      n1 = (15 + n1 + sign) % 15;
    } else {
      n2 = (15 + n2 + sign) % 15;
    }

    *note = n2 * 15 + n1;

    return true;
  }

private:
  etl::vector<Variable *, 17> variables_;

  Variable vKit1_;
  Variable vKit2_;
  Variable vBitDepth_;
  Variable vOffset1_;
  Variable vLength1_;
  Variable vLoop1_;
  Variable vOffset2_;
  Variable vLength2_;
  Variable vLoop2_;
  Variable vSpeed_;
  Variable vClip_;

  void RunCommand(int channel);
  void CommandInitArp(int channel, uint16_t value);

  lsdjkit_parameters_t getInstrumentParameters(uint8_t note);
};

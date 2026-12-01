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

#ifndef _PROJECT_H_
#define _PROJECT_H_

#include "Application/Instruments/InstrumentBank.h"
#include "Application/Persistency/PersistencyService.h"
#include "Application/Persistency/Persistent.h"
#include "Foundation/Observable.h"
#include "Foundation/Types/Types.h"
#include "Foundation/Variables/StringVariable.h"
#include "Foundation/Variables/VariableContainer.h"
#include "Foundation/Variables/WatchedVariable.h"
#include "Song.h"

#define MAX_TAP 3

const uint16_t MAX_TEMPO = 300;
const uint16_t MIN_TEMPO = 60;
const uint16_t DEFAULT_TEMPO = 138;

// Defaults of the project variables, see VariableDefaults.cpp
#define DEFAULT_CHANNEL_VOLUME 99
#define DEFAULT_MASTER_VOLUME 60
#define DEFAULT_DELAY_TIME 0x0C
#define DEFAULT_DELAY_FEEDBACK 0x60
#define DEFAULT_DELAY_WET 0x80

class Project : public Persistent, public VariableContainer, I_Observer {
public:
  Project(const char *name);
  ~Project();
  void Load(const char *name);
  void Purge();
  int PurgeInstruments();
  int PurgeSamples();

  Song song_;

  int GetMasterVolume();
  int GetDelayTime();     // in ticks
  int GetDelayFeedback(); // 0..FF
  int GetDelayWet();      // 0..FF
  bool GetMasterEqOn();
  int GetMasterEqLow();  // 0..FF, 0x80 is flat
  int GetMasterEqMid();  // 0..FF, 0x80 is flat
  int GetMasterEqHigh(); // 0..FF, 0x80 is flat
  bool GetMasterCompOn();
  int GetMasterCompThreshold(); // 0..FF
  int GetMasterCompRatio();     // 0..FF
  int GetMasterCompRelease();   // 0..FF
  int GetChannelVolume(int channel);
  bool Wrap();
  void OnTempoTap();
  void NudgeTempo(int value);
  int GetScale();
  uint8_t GetScaleRoot();
  int GetTempo(); // Takes nudging into account
  int GetTranspose();
  void GetProjectName(char *name);
  void SetProjectName(const char *name);
  const StringWatchedVariable<MAX_PROJECT_NAME_LENGTH> &GetProjectNameString() const {
    return projectName_;
  }
  bool SampleInUse(etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> filename);

  void Trigger();

  // I_Observer
  virtual void Update(Observable &o, I_ObservableData *d);

  InstrumentBank *GetInstrumentBank();

  // Persistent
  virtual void SaveContent(JsonWriter &writer);
  virtual void RestoreContent(JsonReader &reader);

private:
  etl::vector<Variable *, 28> variables_;

  InstrumentBank instrumentBank_;
  int tempoNudge_;
  unsigned long lastTap_[MAX_TAP];
  unsigned int tempoTapCount_;

  // variables
  WatchedVariable tempo_;
  Variable masterVolume_;
  // Individual channel volume variables instead of using an array
  // as initialization of such a large array causes in constructors causes stack
  // overflow issues
  Variable channelVolume1_;
  Variable channelVolume2_;
  Variable channelVolume3_;
  Variable channelVolume4_;
  Variable channelVolume5_;
  Variable channelVolume6_;
  Variable channelVolume7_;
  Variable channelVolume8_;
  Variable wrap_;
  Variable transpose_;
  Variable scale_;
  Variable scaleRoot_;
  Variable phraseLength_;
  Variable phraseDivision_;
  Variable delayTime_;
  Variable delayFeedback_;
  Variable delayWet_;
  Variable masterEqOn_;
  Variable masterEqLow_;
  Variable masterEqMid_;
  Variable masterEqHigh_;
  Variable masterCompOn_;
  Variable masterCompThreshold_;
  Variable masterCompRatio_;
  Variable masterCompRelease_;
  StringWatchedVariable<MAX_PROJECT_NAME_LENGTH> projectName_;
};

#endif

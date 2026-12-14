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

#ifndef _MIDI_INSTRUMENT_H_
#define _MIDI_INSTRUMENT_H_

#include "Application/Model/Song.h"
#include "Application/Persistency/PersistenceConstants.h"
#include "Externals/etl/include/etl/string.h"
#include "I_Instrument.h"
#include "MidiInstrumentTypes.h"
#include "Services/Midi/MidiMessage.h"
#include "Services/Midi/MidiService.h"

#define INITIAL_NOTE_VELOCITY 0x7F

// Constants for MIDI pitch bend.
#define PB_CENTER 8192
#define PB_MAX 16383
#define PB_7BIT_MAX 127
// Pitch bend constants for exponential interpolation.
#define PB_MAX_GROWTH_FACTOR 2.0f
#define PB_MIN_GROWTH_FACTOR 1.0001f
#define PB_MAX_ALPHA 0.5f
#define PB_CURVE_SHAPE 2.0f

class MidiInstrument : public I_Instrument {

public:
  MidiInstrument();
  virtual ~MidiInstrument();

  virtual bool Init();

  // Start & stop the instument
  virtual void InitVoice(int channel) override;
  virtual bool Start(int channel, unsigned char note, uint8_t volume, bool retrigger = true);
  virtual void Stop(int channel);

  virtual void SetStepVolume(int channel, uint8_t volume);

  // size refers to the number of samples
  // should always fill interleaved stereo / 16bit
  virtual bool Render(int channel, fixed *buffer, int size, bool updateTick);
  virtual void ProcessCommand(int channel, Token token, uint16_t value);
  virtual bool SupportsCommand(Token token) override;

  virtual bool IsInitialized();

  virtual bool IsEmpty() {
    return false;
  };

  virtual InstrumentType GetType() {
    return IT_MIDI;
  };

  virtual etl::string<MAX_INSTRUMENT_NAME_LENGTH> GetDefaultName();

  virtual void OnStart();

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

  void SetChannel(int i);
  void SendProgramChange(int channel, int program);
  // one control change on a MIDI channel, value is clamped to 7 bit
  void SendControlChange(int midiChannel, uint8_t controller, uint16_t value);
  void SendProgramChangeWithNote(int channel, int program);

  // Static callback for handling delayed note-off messages
  static void NoteOffCallback();

  // Structure to hold note-off information
  struct NoteOffInfo {
    int channel;
    static NoteOffInfo current;
    uint8_t note;
  };

private:
  etl::vector<Variable *, 8> variables_;

  uint32_t stepVolume_;
  int remainingTicks_;
  bool playing_;
  bool retrig_;
  int retrigLoop_;
  char velocity_ = 127;
  TableSaveState tableState_;
  uint8_t pitchBendTarget_;
  uint8_t pitchBendSpeed_;
  float pitchBendCurrent_;
  float pitchBendStep_;
  float interpolationAlpha_ = 0.1f;
  bool pitchBend_;
  bool useLogCurve_;

  Variable channel_;
  Variable noteLen_;
  Variable program_;
  static MidiService *svc_;
  static TimerService *timerSvc_;
};

#endif

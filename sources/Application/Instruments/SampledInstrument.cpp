/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include <string.h>

#include "Application/Player/SyncMaster.h"
#include "GMBank.h"
#include "SampledInstrument.h"
#include "Services/Audio/Audio.h"
#include "System/Console/Trace.h"

const char *const SampledLoopModeNames[SILM_LAST] = {"oneshot", "loop", "pingpong", "osciltr", "loopsnc"};

SampledInstrument::SampledInstrument(etl::ivector<Variable *> *list)
    : I_Instrument(list), running_(false), legacyGMInstrument_(NO_GM_INSTRUMENT) {
  tableState_.Reset();
}

SampledInstrument::~SampledInstrument() {
}

bool SampledInstrument::Init() {
  tableState_.Reset();
  return true;
}

void SampledInstrument::OnStart() {
  tableState_.Reset();
}

int SampledInstrument::GetTable() {
  int result = table_.GetInt();
  if (result > TABLE_COUNT) {
    return VAR_OFF;
  }
  return result;
}

bool SampledInstrument::GetTableAutomation() {
  return tableAutomation_.GetBool();
}

void SampledInstrument::GetTableState(TableSaveState &state) {
  memcpy(state.hopCount_, tableState_.hopCount_, sizeof(uint8_t) * TABLE_STEPS * 3);
  memcpy(state.position_, tableState_.position_, sizeof(int) * 3);
  state.groove_ = tableState_.groove_;
}

void SampledInstrument::SetTableState(TableSaveState &state) {
  memcpy(tableState_.hopCount_, state.hopCount_, sizeof(uint8_t) * TABLE_STEPS * 3);
  memcpy(tableState_.position_, state.position_, sizeof(int) * 3);
  tableState_.groove_ = state.groove_;
}

// the GM instrument of a "rompler" saved before the split, the bank and the Rompler pick it up after restoring
bool SampledInstrument::RestoreUnknownVariable(JsonReader &reader) {
  if (!reader.KeyIs(Token(Token::SampleInstrumentGMInstrument).c_str())) {
    return false;
  }
  const int value = reader.ReadInt();
  if (!reader.HadError() && value >= 0 && value < GMBank::presetCount()) {
    legacyGMInstrument_ = static_cast<int16_t>(value);
  }
  return true;
}

/******************************************************************************
 * playback                                                                   *
 ******************************************************************************/

void SampledInstrument::InitVoice(int channel) {
  voices_[channel].sampled.init();
}

bool SampledInstrument::Start(int channel, unsigned char note, uint8_t volume, bool retrigger) {
  // a sample that changed while running is picked up now
  prepareStart();

  running_ = true;

  if (!hasSource()) {
    return false;
  }

  // the voice is kept across notes so lastMidiNote (legato base) survives between notes, AcquireVoice() seeds it
  // with -1 when the channel changes owner
  sampled_voice_t &v = voices_[channel].sampled;
  v.midiNote = note;

  if (v.lastMidiNote == -1) {
    // to prevent the first LEG from going bonkers
    v.lastMidiNote = note;
  }

  sampled_zone_t zone;
  if (!resolveZone(note, zone) || zone.buffer == nullptr) {
    return false;
  }

  const float driverRate = float(Audio::GetInstance()->GetSampleRate());
  const float tickSampleCount = SyncMaster::GetInstance()->GetTickSampleCount();
  v.note_on(zone, note, EffectiveVolume(channel, volume), EffectivePan(), retrigger, driverRate, tickSampleCount);

  // a clean start (there was an instrument on the step) forgets what the commands did
  if (retrigger) {
    ResetChannelFilter(channel);
  }
  return true;
}

void SampledInstrument::Stop(int channel) {
  voices_[channel].sampled.note_off();
}

void SampledInstrument::ApplyPan(int channel, uint8_t pan) {
  voices_[channel].sampled.set_pan(pan);
}

void SampledInstrument::SetStepVolume(int channel, uint8_t volume) {
  voices_[channel].sampled.set_step_volume(EffectiveVolume(channel, volume));
}

bool SampledInstrument::Render(int channel, fixed *buffer, int size, bool updateTick) {
  sampled_voice_t &v = voices_[channel].sampled;
  v.lastMidiNote = v.midiNote;

  if (!hasSource() || v.finished) {
    return false;
  }

  UpdateChannelFilter(channel);

  if (updateTick) {
    v.tick(SyncMaster::GetInstance()->GetTickSampleCount());
  }

  v.render(buffer, size, interpolation(),
           [this, channel](fixed *left, fixed *right, bool isMono) { Filter(channel, left, right, isMono); });
  return true;
}

bool SampledInstrument::SupportsCommand(Token token) {
  switch (token) {
    case Token::InstrumentCommandNone:
    case Token::InstrumentCommandArpeggiator:
    case Token::InstrumentCommandFilterCut:
    case Token::InstrumentCommandGateOff:
    case Token::InstrumentCommandFilterResonance:
    case Token::InstrumentCommandLegato:
    case Token::InstrumentCommandLoopOffset:
    case Token::InstrumentCommandLowPassFilter:
    case Token::InstrumentCommandPan:
    case Token::InstrumentCommandPitchFineTune:
    case Token::InstrumentCommandPitchSlide:
    case Token::InstrumentCommandPlayOfset:
    case Token::InstrumentCommandRetrigger:
    case Token::InstrumentCommandTimeStretch:
    case Token::InstrumentCommandVibrato:
    case Token::InstrumentCommandVolume:
    case Token::InstrumentCommandSetInstrumentParameter:
      return true;
    default:
      return false;
  }
}

void SampledInstrument::ProcessCommand(int channel, Token token, uint16_t value) {
  if (token == Token::InstrumentCommandSetInstrumentParameter) {
    // the instrument types have no parameters of their own yet
    SetBaseParameter(channel, value >> 8, value & 0xFF);
    return;
  }

  if (!hasSource()) {
    return;
  }

  sampled_voice_t &v = voices_[channel].sampled;

  switch (token) {
    case Token::InstrumentCommandGateOff:
      Stop(channel);
      break;

    case Token::InstrumentCommandLoopOffset:
      v.command_loop_offset(value);
      break;

    case Token::InstrumentCommandPlayOfset:
      v.command_play_offset(value);
      break;

    case Token::InstrumentCommandArpeggiator:
      v.command_arp(value);
      break;

    case Token::InstrumentCommandVolume:
      v.command_volume(value, SyncMaster::GetInstance()->GetTickSampleCount());
      break;

    case Token::InstrumentCommandPan:
      v.command_pan(value, SyncMaster::GetInstance()->GetTickSampleCount());
      break;

    // the filter commands take effect at once, there is no slide
    case Token::InstrumentCommandFilterCut:
      SetFilterCutoff(channel, value & 0xFF);
      break;

    case Token::InstrumentCommandFilterResonance:
      SetFilterResonance(channel, value & 0xFF);
      break;

    case Token::InstrumentCommandLowPassFilter:
      // high byte: cutoff (FF = all pass), low byte: resonance
      SetFilterCutoffResonance(channel, value >> 8, value & 0xFF);
      break;

    case Token::InstrumentCommandPitchSlide:
      v.command_pitch_slide(value);
      break;

    case Token::InstrumentCommandLegato:
      v.command_legato(value);
      break;

    case Token::InstrumentCommandPitchFineTune:
      v.command_fine_tune(value);
      break;

    case Token::InstrumentCommandRetrigger:
      v.command_retrigger(value);
      break;

    case Token::InstrumentCommandVibrato:
      v.command_vibrato(value);
      break;

    case Token::InstrumentCommandTimeStretch:
      v.command_time_stretch(value);
      break;

    default:
      break;
  }
}

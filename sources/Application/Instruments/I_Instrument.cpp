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

#include "I_Instrument.h"
#include "Application/Persistency/PersistenceConstants.h"
#include "Application/Persistency/VariableJson.h"
#include "Application/Utils/char.h"
#include "Foundation/Constants/Version.h"
#include "System/Console/Trace.h"

Voice I_Instrument::voices_[SONG_CHANNEL_COUNT];
I_Instrument::note_retrigger_t I_Instrument::retrigger_[SONG_CHANNEL_COUNT];
I_Instrument *I_Instrument::voiceOwner_[SONG_CHANNEL_COUNT];
I_Instrument::channel_params_t I_Instrument::channelParams_[SONG_CHANNEL_COUNT];
I_Instrument::channel_filter_t I_Instrument::channelFilter_[SONG_CHANNEL_COUNT];
filter_t I_Instrument::filters_[SONG_CHANNEL_COUNT];
equalizer_t I_Instrument::equalizers_[SONG_CHANNEL_COUNT];
compressor_t I_Instrument::compressors_[SONG_CHANNEL_COUNT];

I_Instrument::~I_Instrument() {
  // Virtual destructor implementation
}

void I_Instrument::ReleaseVoices(I_Instrument *instrument) {
  for (int i = 0; i < SONG_CHANNEL_COUNT; i++) {
    if (voiceOwner_[i] == instrument) {
      voiceOwner_[i] = nullptr;
    }
  }
}

void I_Instrument::ReleaseAllVoices() {
  for (int i = 0; i < SONG_CHANNEL_COUNT; i++) {
    voiceOwner_[i] = nullptr;
  }
}

bool I_Instrument::SetBaseParameter(int channel, uint8_t index, uint8_t value) {
  if (index >= BP_COUNT) {
    return false;
  }

  // the voice of the channel belongs to another instrument, there is nothing to change
  const bool ownsVoice = voiceOwner_[channel] == this;

  switch (index) {
    case BP_VOLUME:
      if (!ownsVoice) {
        break;
      }
      channelParams_[channel].volume = value;
      // refolds the volume with the step volume of the playing note
      SetStepVolume(channel, channelParams_[channel].stepVolume);
      break;

    case BP_PAN:
      if (!ownsVoice) {
        break;
      }
      channelParams_[channel].pan = value;
      ApplyPan(channel, value);
      break;

    case BP_TABLE:
      {
        // starts the table the way the instrument would, unless automate changed that for this note
        const int8_t automate = channelParams_[channel].automate;
        StartChannelTable(channel, value, automate >= 0 ? automate != 0 : GetTableAutomation());
        break;
      }

    case BP_AUTOMATE:
      {
        channelParams_[channel].automate = value ? 1 : 0;
        // a table that is running changes over to the new mode, it starts from its first row
        TablePlayback &tpb = TablePlayback::GetTablePlayback(channel);
        TablePlayback &atp = TablePlayback::GetAutomationPlayback(channel);
        Table *running = tpb.GetTable() ? tpb.GetTable() : atp.GetTable();
        if (running) {
          if (value) {
            atp.Start(this, *running, true);
            tpb.Stop();
          } else {
            atp.Stop();
            tpb.Start(this, *running, false);
          }
        }
        break;
      }

    default:
      break;
  }
  return true;
}

void I_Instrument::StartChannelTable(int channel, int table, bool automated) {
  TablePlayback &tpb = TablePlayback::GetTablePlayback(channel);
  TablePlayback &atp = TablePlayback::GetAutomationPlayback(channel);

  if (table < 0 || table >= TABLE_COUNT) {
    tpb.Stop();
    atp.Stop();
    return;
  }

  Table &t = TableHolder::GetInstance()->GetTable(table);
  if (automated) {
    atp.Start(this, t, true);
    tpb.Stop();
  } else {
    atp.Stop();
    tpb.Start(this, t, false);
  }
}

constexpr Token I_Instrument::EffectParameterTokens[12];

uint8_t *I_Instrument::EffectParameter(Token token) {
  switch (token) {
    case Token::SampleInstrumentFilterCutOff:
      return &filter_.cutoff;
    case Token::SampleInstrumentFilterResonance:
      return &filter_.resonance;
    case Token::SampleInstrumentFilterType:
      return &filter_.mix;
    case Token::SampleInstrumentFilterMode:
      return &filter_.mode;
    case Token::InstrumentParameterEqOn:
      return &eq_.on;
    case Token::InstrumentParameterEqLow:
      return &eq_.low;
    case Token::InstrumentParameterEqMid:
      return &eq_.mid;
    case Token::InstrumentParameterEqHigh:
      return &eq_.high;
    case Token::InstrumentParameterCompOn:
      return &comp_.on;
    case Token::InstrumentParameterCompThreshold:
      return &comp_.threshold;
    case Token::InstrumentParameterCompRatio:
      return &comp_.ratio;
    case Token::InstrumentParameterCompRelease:
      return &comp_.release;
    default:
      return nullptr;
  }
}

uint8_t *I_Instrument::EffectParameterByName(const char *name, bool &isSwitch) {
  for (Token token : EffectParameterTokens) {
    if (strcasecmp(token.c_str(), name) == 0) {
      isSwitch = (token == Token::InstrumentParameterEqOn) || (token == Token::InstrumentParameterCompOn);
      return EffectParameter(token);
    }
  }
  return nullptr;
}

void I_Instrument::ResetEffects() {
  filter_ = filter_params_t();
  eq_ = eq_params_t();
  comp_ = comp_params_t();
}

bool I_Instrument::EffectsModified() {
  filter_params_t filterDefault;
  eq_params_t eqDefault;
  comp_params_t compDefault;
  return memcmp(&filter_, &filterDefault, sizeof(filter_)) != 0 || memcmp(&eq_, &eqDefault, sizeof(eq_)) != 0 ||
         memcmp(&comp_, &compDefault, sizeof(comp_)) != 0;
}

void I_Instrument::CopyEffectsFrom(I_Instrument &other) {
  filter_ = other.filter_;
  eq_ = other.eq_;
  comp_ = other.comp_;
}

void I_Instrument::UpdateFilter(int channel, fixed cutoff, fixed resonance) {
  filter_update(filters_[channel], cutoff, resonance, filter_.mix, filter_.mode);
}

void I_Instrument::UpdateFilter(int channel) {
  UpdateFilter(channel, fl2fp(filter_.cutoff / 255.0f), fl2fp(filter_.resonance / 255.0f));
}

void I_Instrument::SetFilterCutoff(int channel, uint8_t cutoff) {
  // the voice of the channel belongs to another instrument, its filter is not ours to change
  if (voiceOwner_[channel] != this) {
    return;
  }
  channelFilter_[channel].cutoff = cutoff;
  UpdateChannelFilter(channel);
}

void I_Instrument::SetFilterResonance(int channel, uint8_t resonance) {
  if (voiceOwner_[channel] != this) {
    return;
  }
  channelFilter_[channel].resonance = resonance;
  UpdateChannelFilter(channel);
}

void I_Instrument::SetFilterCutoffResonance(int channel, uint8_t cutoff, uint8_t resonance) {
  if (voiceOwner_[channel] != this) {
    return;
  }
  channelFilter_[channel].cutoff = cutoff;
  channelFilter_[channel].resonance = resonance;
  UpdateChannelFilter(channel);
}

void I_Instrument::UpdateChannelFilter(int channel) {
  const channel_filter_t &f = channelFilter_[channel];
  const uint8_t cutoff = (f.cutoff >= 0) ? (uint8_t)f.cutoff : filter_.cutoff;
  const uint8_t resonance = (f.resonance >= 0) ? (uint8_t)f.resonance : filter_.resonance;
  UpdateFilter(channel, fl2fp(cutoff / 255.0f), fl2fp(resonance / 255.0f));
}

void I_Instrument::ProcessEqualizer(int channel, fixed *buffer, int size) {
  equalizer_t &eq = equalizers_[channel];
  if (!eq_.on) {
    eq.active = false;
    return;
  }
  // restart from silence so switching it on doesn't click on stale state
  if (!eq.active) {
    eq.reset();
    eq.active = true;
  }
  eq.set_low(eq_.low);
  eq.set_mid(eq_.mid);
  eq.set_high(eq_.high);

  eq.process_buffer(buffer, size);
}

void I_Instrument::ProcessCompressor(int channel, fixed *buffer, int size) {
  compressor_t &comp = compressors_[channel];
  if (!comp_.on) {
    comp.active = false;
    return;
  }
  // restart from unity gain so switching it on doesn't click on stale state
  if (!comp.active) {
    comp.reset();
    comp.active = true;
  }
  comp.set(comp_.threshold, comp_.ratio, comp_.release);
  comp.process_buffer(buffer, size);
}

// {"type": "rompler", "version": "0.5.0", "name": "kick", "variables": {"InstrumentParameterVolume": 255, ...},
//  "effects": {"InstrumentParameterEqOn": true, ...}}
// the type comes first, it is needed to create the instrument before the rest is read
void I_Instrument::SaveContent(JsonWriter &writer) {
  writer.String(JSON_KEY_TYPE, InstrumentTypeNames[GetType()].persistence);
  writer.String(JSON_KEY_VERSION, PRODUCT_VERSION);
  if (PersistenceFormat() > 0) {
    writer.Int(JSON_KEY_FORMAT, PersistenceFormat());
  }

  // Save the instrument name as its not stored in the Variables
  if (!name_.empty()) {
    writer.String(JSON_KEY_NAME, name_.c_str());
  }

  writer.BeginObject(JSON_KEY_VARIABLES);
  for (auto it = Variables()->begin(); it != Variables()->end(); it++) {
    WriteVariableJson(writer, **it);
  }
  writer.EndObject();

  // The equalizer and compressor settings are not Variables, they are saved the same way though
  writer.BeginObject(JSON_KEY_EFFECTS);
  for (Token token : EffectParameterTokens) {
    const bool isOn = (token == Token::InstrumentParameterEqOn) || (token == Token::InstrumentParameterCompOn);
    if (isOn) {
      writer.Bool(token.c_str(), *EffectParameter(token) != 0);
    } else {
      writer.Int(token.c_str(), *EffectParameter(token));
    }
  }
  writer.EndObject();
}

bool I_Instrument::RestoreKey(JsonReader &reader) {
  if (reader.KeyIs(JSON_KEY_TYPE) || reader.KeyIs(JSON_KEY_VERSION)) {
    char text[32];
    reader.ReadString(text, sizeof(text));
    // TODO: We already know the instrument type so need to validate it matches the imported one here
    Trace::Log("I_INSTRUMENT", "Instrument %s from file: %s", reader.Key(), text);
    return true;
  }

  // the layout is told apart by the instrument bank before the instrument is created, nothing to do with it here
  if (reader.KeyIs(JSON_KEY_FORMAT)) {
    reader.ReadInt();
    return true;
  }

  if (reader.KeyIs(JSON_KEY_NAME)) {
    char text[MAX_VARIABLE_STRING_LENGTH + 1];
    reader.ReadString(text, sizeof(text));
    if (!reader.HadError()) {
      SetName(text);
      Trace::Log("I_INSTRUMENT", "Set instrument name: %s", text);
    }
    return true;
  }

  if (reader.KeyIs(JSON_KEY_VARIABLES)) {
    if (!reader.BeginObject()) {
      return true;
    }
    while (reader.NextKey()) {
      // Find the variable with this name and set its value
      Variable *found = nullptr;
      for (auto it = Variables()->begin(); it != Variables()->end(); it++) {
        if (!strcasecmp((*it)->GetName(), reader.Key())) {
          found = *it;
          break;
        }
      }
      if (found) {
        ReadVariableJson(reader, *found);
      } else if (!RestoreUnknownVariable(reader)) {
        Trace::Error("Parameter '%s' not found in instrument", reader.Key());
        reader.Skip();
      }
    }
    return true;
  }

  if (reader.KeyIs(JSON_KEY_EFFECTS)) {
    if (!reader.BeginObject()) {
      return true;
    }
    while (reader.NextKey()) {
      bool isSwitch = false;
      uint8_t *param = EffectParameterByName(reader.Key(), isSwitch);
      if (!param) {
        reader.Skip();
      } else if (isSwitch) {
        const bool on = reader.ReadBool();
        *param = on ? 1 : 0;
      } else {
        const int value = reader.ReadInt();
        const int max = (param == &filter_.mode) ? FM_LAST - 1 : 0xFF;
        *param = (value < 0) ? 0 : ((value > max) ? max : value);
      }
    }
    return true;
  }
  return false;
}

void I_Instrument::RestoreContent(JsonReader &reader) {
  while (reader.NextKey()) {
    if (!RestoreKey(reader)) {
      reader.Skip();
    }
  }

  RestoreFinished();
}

// Update any UI variables that represent the instrument name
void I_Instrument::RestoreFinished() {
  Variable *nameVar = FindVariable(Token::InstrumentName);
  if (nameVar && !name_.empty()) {
    nameVar->SetString(name_.c_str());
  }
}

void I_Instrument::Purge() {
  for (auto it = Variables()->begin(); it != Variables()->end(); it++) {
    (*it)->Reset();
  }
  ResetEffects();
}

void I_Instrument::noteDisplay(uint8_t note, char (&out)[4]) {
  if (note == NO_NOTE) {
    npf_snprintf(out, sizeof(out), "---");
  } else if (note == NOTE_OFF) {
    npf_snprintf(out, sizeof(out), "off");
  } else {
    noteToString(note, out);
  }
}

void I_Instrument::focusedNoteDisplay(uint8_t note, char (&line)[12]) {
  char (&noteOut)[4] = *reinterpret_cast<char (*)[4]>(line);
  noteDisplay(note, noteOut);
}

void I_Instrument::noteDisplayCondensed(uint8_t note, char (&line1)[3], char (&line2)[3]) {
  npf_snprintf(line2, sizeof(line2), "  ");

  if (note == NO_NOTE) {
    strcpy(line1, "--");
  } else if (note == NOTE_OFF) {
    strcpy(line1, "off");
  } else {
    char buf[4];
    noteToString(note, buf);

    line1[0] = buf[0];
    line1[1] = buf[1];
    line1[2] = '\0';

    line2[0] = ' ';
    line2[1] = buf[2];
    line2[2] = '\0';
  }
}

void I_Instrument::ArmNoteRetrigger(int channel, uint16_t value) {
  note_retrigger_t &r = retrigger_[channel];
  r.loop = value & 0xFF;
  r.count = r.loop;
  r.active = r.loop != 0;
}

void I_Instrument::TickNoteRetrigger(int channel) {
  note_retrigger_t &r = retrigger_[channel];
  if (!r.active || --r.count > 0) {
    return;
  }
  r.count = r.loop;

  // Start clears the retrigger, so the state is put back afterwards
  const note_retrigger_t saved = r;
  Start(channel, saved.note, saved.volume, true);
  retrigger_[channel] = saved;
}

void I_Instrument::RememberNote(int channel, unsigned char note, uint8_t volume) {
  note_retrigger_t &r = retrigger_[channel];
  r.note = note;
  r.volume = volume;
  r.active = false;
}

void I_Instrument::ClearNoteRetrigger(int channel) {
  retrigger_[channel].active = false;
}

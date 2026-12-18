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

#include "InstrumentBank.h"
#include "Application/Instruments/MidiInstrument.h"
#include "Application/Instruments/SamplePool.h"
#include "Application/Model/Config.h"
#include "Application/Persistency/PersistencyService.h"
#include "Application/Player/PlayerMixer.h"
#include "Application/Utils/char.h"
#include "ChiptuneInstrument.h"
#include "DrumInstrument.h"
#include "LSDJKitInstrument.h"
#include "MidiInstrument.h"
#include "RomplerInstrument.h"
#include "SlicerInstrument.h"
#include "StackInstrument.h"
#include "System/io/Status.h"

#define XML_DEBUG_LOGGING 1

// Contain all instrument definition
InstrumentBank::InstrumentBank() : Persistent(JSON_NODE_INSTRUMENT_BANK), instrumentPool_() {

  for (size_t i = 0; i < instruments_.max_size(); i++) {
    instruments_[i] = &none_;
  }

  Status::Set("All instruments preloaded");
}

InstrumentBank::~InstrumentBank() {
  Reset();
}

void InstrumentBank::Reset() {
  instrumentPool_.release_all();

  // all instruments are gone, their addresses will be reused by new ones
  I_Instrument::ReleaseAllVoices();

  for (size_t i = 0; i < instruments_.max_size(); i++) {
    instruments_[i] = &none_;
  }
  sidOscCount = 0;
}

I_Instrument *InstrumentBank::GetInstrument(int i) {
  return (i != NO_INSTRUMENT) ? instruments_[i] : nullptr;
}

// "instruments": [{"id": 3, "type": "rompler", ...}] of the instruments that are not empty, the id and the type come
// first: the instrument is created from them before the rest is read
void InstrumentBank::SaveContent(JsonWriter &writer) {
  writer.BeginArray(JSON_KEY_INSTRUMENTS);
  int i = 0;
  for (auto &instr : instruments_) {
    if (!instr->IsEmpty()) {
      writer.BeginObject();
      writer.Int(JSON_KEY_ID, i);
      // Let the instrument save its own content
      instr->SaveContent(writer);
      writer.EndObject();
    }
    i++;
  }
  writer.EndArray();
}

void InstrumentBank::RestoreContent(JsonReader &reader) {
  while (reader.NextKey()) {
    if (!reader.KeyIs(JSON_KEY_INSTRUMENTS)) {
      reader.Skip();
      continue;
    }
    if (!reader.BeginArray()) {
      return;
    }
    while (reader.NextElement()) {
      if (!reader.BeginObject()) {
        return;
      }
      int id = -1;
      InstrumentType instrType = IT_ROMPLER; // default if no type in the file
      // a type name this firmware does not know (e.g. the removed "sample" type): the slot stays empty and the
      // members of the instrument are skipped
      bool unknownType = false;
      // the layout of the type ("format", see I_Instrument::PersistenceFormat), 0 when the file has none
      int format = 0;
      // a "rompler" without a format is one from before the Slicer / Rompler split
      bool legacyRompler = false;
      I_Instrument *instr = nullptr;

      // the instrument is created when the first member that is not its id, type, version or format shows up
      auto createInstrument = [&]() {
        if (instr || unknownType || id < 0 || id >= MAX_INSTRUMENT_COUNT) {
          return;
        }
        // Before the split the Rompler was one sample with slices or a GM instrument. It is restored as a Slicer,
        // one that played a GM instrument is turned into a Rompler afterwards (convertLegacyGMInstrument)
        legacyRompler = (instrType == IT_ROMPLER && format < 2);
        if (legacyRompler) {
          instrType = IT_SLICER;
        }
        if (AssignInstrumentToSlot(instrType, id) != InstrumentAssignResult::Success) {
          Trace::Error("Failed to allocate instrument type:%d", instrType);
          // TODO: need to show user error message that proj file is invalid
          return;
        }
        instr = instruments_[id];
      };

      while (reader.NextKey()) {
        if (reader.KeyIs(JSON_KEY_ID)) {
          id = reader.ReadInt();
        } else if (reader.KeyIs(JSON_KEY_TYPE)) {
          char type[16];
          reader.ReadString(type, sizeof(type));
          unknownType = true;
          for (uint32_t t = 0; t < IT_LAST; t++) {
            if (!strcasecmp(type, InstrumentTypeNames[t].persistence)) {
              instrType = (InstrumentType)t;
              unknownType = false;
              break;
            }
          }
          if (unknownType) {
            Trace::Error("Unknown instrument type '%s' for instrument %d, skipped", type, id);
          }
        } else if (!instr && reader.KeyIs(JSON_KEY_VERSION)) {
          // written right after the type, the format may follow it: the instrument is not created yet
          char version[32];
          reader.ReadString(version, sizeof(version));
          Trace::Log("InstrumentBank", "Instrument %d version: %s", id, version);
        } else if (!instr && reader.KeyIs(JSON_KEY_FORMAT)) {
          format = reader.ReadInt();
        } else {
          createInstrument();
          if (!instr || !instr->RestoreKey(reader)) {
            reader.Skip();
          }
        }
      }
      createInstrument();
      if (instr) {
        instr->RestoreFinished();
        if (legacyRompler) {
          convertLegacyGMInstrument(static_cast<uint8_t>(id));
        }
      }
    }
  }
}

void InstrumentBank::Init() {
}

// Get the next available instance of the given Instrument type from the pool of
// unused Instruments and assign it to the given instrument "slot id"
InstrumentAssignResult InstrumentBank::AssignInstrumentToSlot(InstrumentType type, uint8_t id) {
  I_Instrument *current = nullptr;

  switch (type) {
    case IT_ROMPLER:
      current = instrumentPool_.create<RomplerInstrument>();
      break;
    case IT_SLICER:
      current = instrumentPool_.create<SlicerInstrument>();
      break;
    case IT_MIDI:
      current = instrumentPool_.create<MidiInstrument>();
      break;
    case IT_CHIPTUNE:
      current = instrumentPool_.create<ChiptuneInstrument>();
      break;
    case IT_DRUM:
      current = instrumentPool_.create<DrumInstrument>();
      break;
    case IT_LSDJKIT:
      current = instrumentPool_.create<LSDJKitInstrument>();
      break;
    case IT_STACK:
      current = instrumentPool_.create<StackInstrument>();
      break;
    case IT_NONE:
      instruments_[id] = &none_;
      return InstrumentAssignResult::Success;
    default:
      break;
  }

  if (current == nullptr) {
    Trace::Error("Instrument pool exhausted");
    return InstrumentAssignResult::PoolExhausted;
  }

  if (!current->Init()) {
    Trace::Error("Failed to initialize new %s instrument of type", InstrumentTypeNames[type].full);
    purgeInstrument(current);
    return InstrumentAssignResult::InitFailed;
  }

  instruments_[id] = current;
  return InstrumentAssignResult::Success;
}

void InstrumentBank::purgeInstrument(I_Instrument *instrument) {
  // the pool reuses this address, a new instrument must not inherit the voices
  I_Instrument::ReleaseVoices(instrument);

  switch (instrument->GetType()) {
    case IT_ROMPLER:
      instrumentPool_.destroy(static_cast<RomplerInstrument *>(instrument));
      break;
    case IT_SLICER:
      instrumentPool_.destroy(static_cast<SlicerInstrument *>(instrument));
      break;
    case IT_MIDI:
      instrumentPool_.destroy(static_cast<MidiInstrument *>(instrument));
      break;
    case IT_CHIPTUNE:
      instrumentPool_.destroy(static_cast<ChiptuneInstrument *>(instrument));
      break;
    case IT_DRUM:
      instrumentPool_.destroy(static_cast<DrumInstrument *>(instrument));
      break;
    case IT_LSDJKIT:
      instrumentPool_.destroy(static_cast<LSDJKitInstrument *>(instrument));
      break;
    case IT_STACK:
      instrumentPool_.destroy(static_cast<StackInstrument *>(instrument));
      break;
    case IT_NONE:
      // NA: None is a "singleton" so no need to release from pool
      // BUT it can be assigned to any number of slots
    default:
      break;
  }
}

void InstrumentBank::releaseInstrument(uint16_t id) {
  auto instrument = instruments_[id];

  // The player may have picked this instrument up after the caller decided to
  // replace it (eg. while a confirmation dialog was open). Detach it from any
  // channel first: purgeInstrument() runs the destructor and hands the memory
  // back to the pool, so a channel still holding the pointer would render
  // freed memory.
  //
  // The audio thread renders the channels under the mixer lock, so the instrument is only taken away and destroyed
  // while holding it, otherwise a channel can be in the middle of rendering it.
  PlayerMixer *mixer = PlayerMixer::GetInstance();
  mixer->Lock();
  mixer->ReleaseInstrument(instrument);

  purgeInstrument(instrument);
  instruments_[id] = &none_;
  mixer->Unlock();
}

uint16_t InstrumentBank::GetNextFreeInstrumentSlotId() {
  for (uint16_t i = 0; i < instruments_.max_size(); i++) {
    if (instruments_[i] == &none_) {
      return i;
    }
  }
  return NO_MORE_INSTRUMENT;
}

uint16_t InstrumentBank::Clone(uint16_t i) {
  I_Instrument *src = instruments_[i];

  // Find next available instrument slot
  auto nextFreeInstrumentSlotId = GetNextFreeInstrumentSlotId();

  if (nextFreeInstrumentSlotId == NO_MORE_INSTRUMENT) {
    return NO_MORE_INSTRUMENT;
  }

  InstrumentAssignResult result = AssignInstrumentToSlot(src->GetType(), nextFreeInstrumentSlotId);

  if (result != InstrumentAssignResult::Success) {
    return NO_MORE_INSTRUMENT;
  }

  I_Instrument *dst = instruments_[nextFreeInstrumentSlotId];

  // sanity check not trying to clone into itself
  if (src == dst) {
    return NO_MORE_INSTRUMENT;
  }

  for (auto it = src->Variables()->begin(); it != src->Variables()->end(); it++) {
    Variable *dstV = dst->FindVariable((*it)->GetToken());
    if (dstV) {
      dstV->CopyFrom(**it);
    }
  }
  dst->CopyEffectsFrom(*src);
  return nextFreeInstrumentSlotId;
}

void InstrumentBank::OnStart() {
  for (auto &elem : instruments_) {
    elem->OnStart();
  }
}

uint32_t InstrumentBank::UsedInstrumentCount() const {
  uint32_t count = 0;
  for (auto &elem : instruments_) {
    if (!elem->IsEmpty()) {
      count++;
    }
  }
  return count;
}

void InstrumentBank::OnSampleRemoved(int removedIndex) {
  // Iterate through all instruments and update their sample references
  for (auto &instrument : instruments_) {
    // Only need to check the sample based types
    if (SampledInstrument *sampleInstr = AsSampleBased(instrument)) {
      sampleInstr->OnSampleRemoved(removedIndex);
    }
  }
}

void InstrumentBank::convertLegacyGMInstrument(uint8_t id) {
  SampledInstrument *legacy = AsSampleBased(instruments_[id]);
  if (!legacy || legacy->LegacyGMInstrument() == NO_GM_INSTRUMENT) {
    return;
  }
  const int preset = legacy->LegacyGMInstrument();

  // what the instrument types share: the name, the base variables and the effects
  const etl::string<MAX_INSTRUMENT_NAME_LENGTH> name = legacy->GetUserSetName();
  static constexpr Token baseTokens[] = {Token::InstrumentParameterVolume, Token::InstrumentParameterPan,
                                         Token::InstrumentParameterTable, Token::InstrumentParameterTableAutomation,
                                         Token::InstrumentParameterOutput};
  int baseValues[sizeof(baseTokens) / sizeof(baseTokens[0])];
  for (size_t i = 0; i < sizeof(baseTokens) / sizeof(baseTokens[0]); i++) {
    Variable *v = legacy->FindVariable(baseTokens[i]);
    baseValues[i] = v ? v->GetInt() : 0;
  }
  uint8_t effects[sizeof(I_Instrument::EffectParameterTokens) / sizeof(I_Instrument::EffectParameterTokens[0])];
  for (size_t i = 0; i < sizeof(effects); i++) {
    effects[i] = *legacy->EffectParameter(I_Instrument::EffectParameterTokens[i]);
  }

  purgeInstrument(legacy);
  instruments_[id] = &none_;
  if (AssignInstrumentToSlot(IT_ROMPLER, id) != InstrumentAssignResult::Success) {
    Trace::Error("Failed to convert instrument %d to a Rompler", id);
    return;
  }

  RomplerInstrument *rompler = AsRompler(instruments_[id]);
  if (!name.empty()) {
    rompler->SetName(name.c_str());
  }
  for (size_t i = 0; i < sizeof(baseTokens) / sizeof(baseTokens[0]); i++) {
    if (Variable *v = rompler->FindVariable(baseTokens[i])) {
      v->SetInt(baseValues[i]);
    }
  }
  for (size_t i = 0; i < sizeof(effects); i++) {
    *rompler->EffectParameter(I_Instrument::EffectParameterTokens[i]) = effects[i];
  }
  rompler->ApplyPreset(preset, true);
  rompler->RestoreFinished();
  Trace::Log("InstrumentBank", "Instrument %d: legacy GM rompler loaded as a read-only Rompler of preset %d", id,
             preset);
}

NoneInstrument *InstrumentBank::noneInstrument() {
  return &none_;
}

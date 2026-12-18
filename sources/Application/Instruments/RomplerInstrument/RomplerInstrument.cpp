/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "RomplerInstrument.h"
#include "Application/Instruments/SamplePool.h"
#include "System/Console/Trace.h"
#include "System/Console/nanoprintf.h"
#include <algorithm>
#include <string.h>

RomplerSlotsVariable::RomplerSlotsVariable(RomplerInstrument &instrument)
    : Variable(Token::RomplerInstrumentSlots, 0), instrument_(instrument) {
}

void RomplerSlotsVariable::CopyFrom(Variable &other) {
  // same token, so the same class
  RomplerInstrument &source = static_cast<RomplerSlotsVariable &>(other).instrument_;
  instrument_.slots_ = source.slots_;
  instrument_.preset_ = source.preset_;
  instrument_.readOnly_ = source.readOnly_;
  instrument_.changed();
}

void RomplerSlotsVariable::Reset() {
  instrument_.ClearAllSlots();
}

bool RomplerSlotsVariable::IsModified() {
  return instrument_.HasData();
}

RomplerInstrument::RomplerInstrument()
    : SampledInstrument(&variables_), preset_(NO_GM_INSTRUMENT), readOnly_(false),
      transpose_(Token::RomplerInstrumentTranspose, 0), slotsVar_(*this) {
  for (auto &slot : slots_) {
    slot.clear();
  }
  InsertBaseVariables();
  variables_.push_back(&slotsVar_);
  variables_.push_back(&transpose_);
}

void RomplerInstrument::changed() {
  SetChanged();
  NotifyObservers();
}

/******************************************************************************
 * I_Instrument                                                               *
 ******************************************************************************/

bool RomplerInstrument::IsInitialized() {
  return hasSource();
}

bool RomplerInstrument::IsEmpty() {
  return !HasData();
}

bool RomplerInstrument::IsTransposable() {
  // the GM presets from 128 on are drum kits, they are not transposable
  return !(readOnly_ && preset_ >= 128);
}

void RomplerInstrument::Purge() {
  for (auto it = Variables()->begin(); it != Variables()->end(); it++) {
    (*it)->Reset();
  }
}

etl::string<MAX_INSTRUMENT_NAME_LENGTH> RomplerInstrument::GetDisplayName() {
  auto userSetName = I_Instrument::GetUserSetName();
  if (!userSetName.empty()) {
    return userSetName;
  }

  etl::string<MAX_INSTRUMENT_NAME_LENGTH> name;
  const char *text = nullptr;
  char sampleName[MAX_INSTRUMENT_FILENAME_LENGTH + 1] = {0};
  if (preset_ >= 0 && preset_ < GMBank::presetCount()) {
    text = GMBank::nameForPreset(preset_);
  } else {
    // the sample of the first slot that has one, without the extension
    for (uint8_t i = 0; i < SlotCount && text == nullptr; i++) {
      if (slots_[i].used()) {
        SlotSampleName(i, sampleName, sizeof(sampleName));
        char *dot = strrchr(sampleName, '.');
        if (dot) {
          *dot = '\0';
        }
        text = sampleName;
      }
    }
  }
  if (text == nullptr) {
    return etl::string<MAX_INSTRUMENT_NAME_LENGTH>("No Sample");
  }
  for (size_t i = 0; text[i] != '\0' && i < name.capacity(); i++) {
    name.push_back(text[i]);
  }
  return name;
}

/******************************************************************************
 * sample pool references                                                     *
 ******************************************************************************/

bool RomplerInstrument::UsesSample(int index) {
  if (index < 0) {
    return false;
  }
  for (const auto &slot : slots_) {
    if (slot.sample == index) {
      return true;
    }
  }
  return false;
}

void RomplerInstrument::OnSampleRemoved(int removedIndex) {
  bool modified = false;
  for (auto &slot : slots_) {
    if (slot.sample < 0) {
      continue;
    }
    if (slot.sample == removedIndex) {
      // the slot keeps its notes and settings, it has nothing to play any more
      slot.sample = NO_SAMPLE;
      modified = true;
    } else if (slot.sample > removedIndex) {
      slot.sample--;
      modified = true;
    }
  }
  if (modified) {
    changed();
  }
}

/******************************************************************************
 * slots                                                                      *
 ******************************************************************************/

const rompler_slot_t &RomplerInstrument::GetSlot(uint8_t slot) const {
  return slots_[std::min<uint8_t>(slot, SlotCount - 1)];
}

bool RomplerInstrument::IsSlotUsed(uint8_t slot) const {
  return slot < SlotCount && slots_[slot].used();
}

bool RomplerInstrument::HasData() const {
  if (preset_ >= 0) {
    return true;
  }
  for (const auto &slot : slots_) {
    if (!slot.isEmpty()) {
      return true;
    }
  }
  return false;
}

int RomplerInstrument::SlotForNote(uint8_t note) const {
  if (readOnly_) {
    return -1;
  }
  // the ranges go up with the slot index and do not overlap
  for (uint8_t i = 0; i < SlotCount; i++) {
    const rompler_slot_t &slot = slots_[i];
    if (slot.used() && slot.hasRange() && note >= slot.low && note <= slot.high) {
      return i;
    }
  }
  return -1;
}

void RomplerInstrument::clampOffsets(uint8_t slot) {
  rompler_slot_t &s = slots_[slot];
  if (s.loopMode >= SILM_LAST) {
    s.loopMode = SILM_ONESHOT;
  }
  const int32_t length = s.used() ? SlotLength(slot) : 0;
  if (length <= 0) {
    return;
  }
  s.offset = std::clamp<int32_t>(s.offset, 0, length - 1);
  s.loopStart = std::clamp<int32_t>(s.loopStart, 0, length);
  s.loopEnd = std::clamp<int32_t>(s.loopEnd, 0, length);
}

void RomplerInstrument::clampNeighbours(uint8_t slot) {
  const rompler_slot_t &edited = slots_[slot];
  if (!edited.hasRange()) {
    return;
  }

  // the slots below end before the edited one, each one below the next
  int limit = int(edited.low) - 1;
  for (int i = int(slot) - 1; i >= 0; i--) {
    rompler_slot_t &s = slots_[i];
    if (!s.hasRange()) {
      continue;
    }
    if (limit < 0) {
      // no notes left for it
      s.low = s.high = NoNote;
      continue;
    }
    s.high = static_cast<uint8_t>(std::min<int>(s.high, limit));
    s.low = static_cast<uint8_t>(std::min<int>(s.low, s.high));
    limit = int(s.low) - 1;
  }

  // the slots above start after it
  limit = int(edited.high) + 1;
  for (int i = int(slot) + 1; i < SlotCount; i++) {
    rompler_slot_t &s = slots_[i];
    if (!s.hasRange()) {
      continue;
    }
    if (limit > 0x7F) {
      s.low = s.high = NoNote;
      continue;
    }
    s.low = static_cast<uint8_t>(std::max<int>(s.low, limit));
    s.high = static_cast<uint8_t>(std::max<int>(s.high, s.low));
    limit = int(s.high) + 1;
  }
}

void RomplerInstrument::sanitizeRanges() {
  int lastHigh = -1;
  for (auto &s : slots_) {
    if (!s.hasRange()) {
      s.low = s.high = NoNote;
      continue;
    }
    if (s.high > 0x7F) {
      s.high = 0x7F;
    }
    if (int(s.low) <= lastHigh) {
      if (lastHigh >= 0x7F) {
        s.low = s.high = NoNote;
        continue;
      }
      s.low = static_cast<uint8_t>(lastHigh + 1);
    }
    if (s.high < s.low) {
      s.high = s.low;
    }
    lastHigh = s.high;
  }
}

bool RomplerInstrument::UpdateSlot(uint8_t slot, const rompler_slot_t &settings) {
  if (readOnly_ || slot >= SlotCount) {
    return false;
  }
  rompler_slot_t &s = slots_[slot];
  s = settings;
  if (s.hasRange()) {
    if (s.high > 0x7F) {
      s.high = 0x7F;
    }
    if (s.high < s.low) {
      s.high = s.low;
    }
  } else {
    s.low = s.high = NoNote;
  }
  clampOffsets(slot);
  clampNeighbours(slot);
  changed();
  return true;
}

bool RomplerInstrument::AssignSampleToSlot(uint8_t slot, int sampleIndex) {
  SamplePool *pool = SamplePool::GetInstance();
  if (slot >= SlotCount || sampleIndex < 0 || sampleIndex >= pool->GetNameListSize()) {
    return false;
  }
  if (readOnly_) {
    // the user edits the slots now, the preset is gone
    readOnly_ = false;
    preset_ = NO_GM_INSTRUMENT;
  }

  rompler_slot_t &s = slots_[slot];
  if (!s.used()) {
    // a new sample: the defaults, the notes keep what they had
    const uint8_t low = s.low;
    const uint8_t high = s.high;
    s.clear();
    s.low = low;
    s.high = high;
  }
  s.sample = static_cast<int16_t>(sampleIndex);
  s.gmEntry = NoGMEntry;
  s.offset = 0;
  s.loopStart = 0;
  s.loopEnd = SlotLength(slot);

  if (!s.hasRange()) {
    // the free notes between the slots next to it
    int low = 0;
    int high = 0x7F;
    for (int i = int(slot) - 1; i >= 0; i--) {
      if (slots_[i].hasRange()) {
        low = slots_[i].high + 1;
        break;
      }
    }
    for (int i = int(slot) + 1; i < SlotCount; i++) {
      if (slots_[i].hasRange()) {
        high = slots_[i].low - 1;
        break;
      }
    }
    if (low <= high && low <= 0x7F) {
      s.low = static_cast<uint8_t>(low);
      s.high = static_cast<uint8_t>(high);
    }
  }
  changed();
  return true;
}

void RomplerInstrument::ClearSlot(uint8_t slot) {
  if (slot >= SlotCount) {
    return;
  }
  slots_[slot].clear();
  changed();
}

void RomplerInstrument::ClearAllSlots() {
  for (auto &slot : slots_) {
    slot.clear();
  }
  preset_ = NO_GM_INSTRUMENT;
  readOnly_ = false;
  changed();
}

int RomplerInstrument::PresetRunCount(int preset) {
  if (preset < 0 || preset >= GMBank::presetCount()) {
    return 0;
  }
  return GMBank::runsForPreset(static_cast<uint16_t>(preset), nullptr, 0);
}

void RomplerInstrument::slotFromEntry(int entryIndex, uint8_t low, uint8_t high, rompler_slot_t &slot) {
  slot.clear();
  const SampleEntry *entry = GMBank::entry(entryIndex);
  if (!entry) {
    return;
  }
  slot.gmEntry = static_cast<int16_t>(entryIndex);
  slot.low = low;
  slot.high = high;
  slot.rootNote = entry->rootNote;
  slot.fineTune = entry->fineTune;
  slot.offset = 0;
  // as the GM bank played before: an entry with a loop start loops, the others play once
  if (entry->loopStart > 0) {
    slot.loopMode = SILM_LOOP;
    slot.loopStart = static_cast<int32_t>(entry->loopStart);
    slot.loopEnd = static_cast<int32_t>(entry->loopEnd);
  } else {
    slot.loopMode = SILM_ONESHOT;
    slot.loopStart = 0;
    slot.loopEnd = static_cast<int32_t>(entry->length);
  }
  slot.attack = entry->attack;
  slot.decay = entry->decay;
  slot.sustain = entry->sustain;
  slot.release = entry->release;
  slot.volume = entry->volume;
}

bool RomplerInstrument::ApplyPreset(int preset, bool forceReadOnly) {
  if (preset < 0 || preset >= GMBank::presetCount()) {
    return false;
  }
  GMNoteRun runs[SlotCount];
  const int count = GMBank::runsForPreset(static_cast<uint16_t>(preset), runs, SlotCount);

  for (auto &slot : slots_) {
    slot.clear();
  }
  preset_ = static_cast<int16_t>(preset);
  readOnly_ = forceReadOnly || count > SlotCount;
  if (!readOnly_) {
    for (int i = 0; i < count; i++) {
      slotFromEntry(runs[i].entry, runs[i].low, runs[i].high, slots_[i]);
    }
  }
  changed();
  return true;
}

/******************************************************************************
 * what a slot plays                                                          *
 ******************************************************************************/

const int16_t *RomplerInstrument::SlotBuffer(uint8_t slot) const {
  if (slot >= SlotCount) {
    return nullptr;
  }
  const rompler_slot_t &s = slots_[slot];
  if (s.sample >= 0) {
    SamplePool *pool = SamplePool::GetInstance();
    if (s.sample >= pool->GetNameListSize()) {
      return nullptr;
    }
    SoundSource *source = pool->GetSource(s.sample);
    return source ? static_cast<const int16_t *>(source->GetSampleBuffer(0)) : nullptr;
  }
  return GMBank::pcm(GMBank::entry(s.gmEntry));
}

int32_t RomplerInstrument::SlotLength(uint8_t slot) const {
  if (slot >= SlotCount) {
    return 0;
  }
  const rompler_slot_t &s = slots_[slot];
  if (s.sample >= 0) {
    SamplePool *pool = SamplePool::GetInstance();
    if (s.sample >= pool->GetNameListSize()) {
      return 0;
    }
    SoundSource *source = pool->GetSource(s.sample);
    return source ? std::max(0, source->GetSize(0)) : 0;
  }
  const SampleEntry *entry = GMBank::entry(s.gmEntry);
  return entry ? static_cast<int32_t>(entry->length) : 0;
}

uint8_t RomplerInstrument::SlotChannelCount(uint8_t slot) const {
  if (slot >= SlotCount) {
    return 0;
  }
  const rompler_slot_t &s = slots_[slot];
  if (s.sample >= 0) {
    SamplePool *pool = SamplePool::GetInstance();
    SoundSource *source = (s.sample < pool->GetNameListSize()) ? pool->GetSource(s.sample) : nullptr;
    return source ? static_cast<uint8_t>(source->GetChannelCount(0)) : 0;
  }
  return GMBank::entry(s.gmEntry) ? 1 : 0;
}

int32_t RomplerInstrument::SlotSampleRate(uint8_t slot) const {
  if (slot >= SlotCount) {
    return 0;
  }
  const rompler_slot_t &s = slots_[slot];
  if (s.sample >= 0) {
    SamplePool *pool = SamplePool::GetInstance();
    SoundSource *source = (s.sample < pool->GetNameListSize()) ? pool->GetSource(s.sample) : nullptr;
    return source ? source->GetSampleRate(0) : 0;
  }
  return GMBank::entry(s.gmEntry) ? GMBank::kSampleRate : 0;
}

void RomplerInstrument::SlotSampleName(uint8_t slot, char *buffer, size_t size) const {
  if (size == 0) {
    return;
  }
  buffer[0] = '\0';
  if (slot >= SlotCount) {
    return;
  }
  const rompler_slot_t &s = slots_[slot];
  if (s.sample >= 0) {
    SamplePool *pool = SamplePool::GetInstance();
    if (s.sample < pool->GetNameListSize()) {
      strncpy(buffer, pool->GetNameList()[s.sample], size - 1);
      buffer[size - 1] = '\0';
    }
  } else if (s.gmEntry >= 0) {
    // the GM bank samples have no names, the preset they come from is the best there is
    if (preset_ >= 0 && preset_ < GMBank::presetCount()) {
      strncpy(buffer, GMBank::nameForPreset(preset_), size - 1);
      buffer[size - 1] = '\0';
    } else {
      npf_snprintf(buffer, size, "GM %03d", s.gmEntry);
    }
  }
}

/******************************************************************************
 * playback                                                                   *
 ******************************************************************************/

bool RomplerInstrument::hasSource() {
  if (readOnly_) {
    return preset_ >= 0;
  }
  for (const auto &slot : slots_) {
    if (slot.used()) {
      return true;
    }
  }
  return false;
}

bool RomplerInstrument::zoneFromSlot(const rompler_slot_t &slot, sampled_zone_t &zone) const {
  if (slot.sample >= 0) {
    SamplePool *pool = SamplePool::GetInstance();
    SoundSource *source = (slot.sample < pool->GetNameListSize()) ? pool->GetSource(slot.sample) : nullptr;
    if (!source) {
      return false;
    }
    zone.buffer = static_cast<const int16_t *>(source->GetSampleBuffer(0));
    zone.length = std::max(0, source->GetSize(0));
    zone.channelCount = static_cast<uint8_t>(source->GetChannelCount(0));
    zone.sampleRate = source->GetSampleRate(0);
  } else {
    const SampleEntry *entry = GMBank::entry(slot.gmEntry);
    if (!entry) {
      return false;
    }
    zone.buffer = GMBank::pcm(entry);
    zone.length = static_cast<int32_t>(entry->length);
    zone.channelCount = 1;
    zone.sampleRate = GMBank::kSampleRate;
  }
  if (zone.buffer == nullptr || zone.length <= 0) {
    return false;
  }
  zone.start = std::clamp<int32_t>(slot.offset, 0, zone.length - 1);
  zone.loopStart = std::clamp<int32_t>(slot.loopStart, 0, zone.length);
  zone.loopEnd = std::clamp<int32_t>(slot.loopEnd, 0, zone.length);
  zone.rootNote = slot.rootNote;
  zone.fineTune = slot.fineTune;
  zone.loopMode = (slot.loopMode < SILM_LAST) ? slot.loopMode : SILM_ONESHOT;
  zone.attack = slot.attack;
  zone.decay = slot.decay;
  zone.sustain = slot.sustain;
  zone.release = slot.release;
  zone.volume = slot.volume;
  zone.slice = false;
  return true;
}

bool RomplerInstrument::resolveZone(uint8_t note, sampled_zone_t &zone) {
  bool found = false;
  if (readOnly_) {
    // the preset as it is, every note plays its own sample entry
    const int entry = GMBank::entryIndexForNote(static_cast<uint16_t>(preset_), note);
    if (entry >= 0) {
      rompler_slot_t slot;
      slotFromEntry(entry, note, note, slot);
      found = zoneFromSlot(slot, zone);
    }
  } else {
    const int slot = SlotForNote(note);
    found = slot >= 0 && zoneFromSlot(slots_[slot], zone);
  }
  if (found) {
    // the transpose moves the pitch: the engine plays note - root, so a lower root raises the note
    zone.rootNote = static_cast<int16_t>(zone.rootNote - transpose_.GetInt());
  }
  return found;
}

/******************************************************************************
 * persistence                                                                *
 ******************************************************************************/

// "preset": 5, "read-only": true, "slots": [{"slot": 0, "low": 0, "high": 59, "sample": "piano.wav", "root": 60, ...},
// {"slot": 1, "low": 60, "high": 127, "gm": 123, ...}] with the slots that are not empty
void RomplerInstrument::SaveContent(JsonWriter &writer) {
  I_Instrument::SaveContent(writer);

  if (preset_ >= 0) {
    writer.Int(JSON_KEY_PRESET, preset_);
    if (readOnly_) {
      writer.Bool(JSON_KEY_READ_ONLY, true);
    }
  }

  bool any = false;
  for (const auto &slot : slots_) {
    any = any || !slot.isEmpty();
  }
  if (!any) {
    return;
  }

  SamplePool *pool = SamplePool::GetInstance();
  writer.BeginArray(JSON_KEY_SLOTS);
  for (uint8_t i = 0; i < SlotCount; i++) {
    const rompler_slot_t &s = slots_[i];
    if (s.isEmpty()) {
      continue;
    }
    writer.BeginObject();
    writer.Int(JSON_KEY_SLOT, i);
    if (s.hasRange()) {
      writer.Int(JSON_KEY_SLOT_LOW, s.low);
      writer.Int(JSON_KEY_SLOT_HIGH, s.high);
    }
    // a pool sample by its name, the indexes change when the pool does
    if (s.sample >= 0 && s.sample < pool->GetNameListSize()) {
      writer.String(JSON_KEY_SLOT_SAMPLE, pool->GetNameList()[s.sample]);
    } else if (s.gmEntry >= 0) {
      writer.Int(JSON_KEY_SLOT_GM, s.gmEntry);
    }
    writer.Int(JSON_KEY_SLOT_ROOT, s.rootNote);
    writer.Int(JSON_KEY_SLOT_FINE_TUNE, s.fineTune);
    writer.Int(JSON_KEY_SLOT_OFFSET, s.offset);
    writer.String(JSON_KEY_SLOT_LOOP_MODE, SampledLoopModeNames[s.loopMode < SILM_LAST ? s.loopMode : 0]);
    writer.Int(JSON_KEY_SLOT_LOOP_START, s.loopStart);
    writer.Int(JSON_KEY_SLOT_LOOP_END, s.loopEnd);
    writer.Int(JSON_KEY_SLOT_ATTACK, s.attack);
    writer.Int(JSON_KEY_SLOT_DECAY, s.decay);
    writer.Int(JSON_KEY_SLOT_SUSTAIN, s.sustain);
    writer.Int(JSON_KEY_SLOT_RELEASE, s.release);
    writer.Int(JSON_KEY_SLOT_VOLUME, s.volume);
    writer.EndObject();
  }
  writer.EndArray();
}

void RomplerInstrument::restoreSlot(JsonReader &reader) {
  if (!reader.BeginObject()) {
    return;
  }
  rompler_slot_t s;
  s.clear();
  int index = -1;
  while (reader.NextKey()) {
    if (reader.KeyIs(JSON_KEY_SLOT)) {
      index = reader.ReadInt();
    } else if (reader.KeyIs(JSON_KEY_SLOT_LOW)) {
      s.low = static_cast<uint8_t>(std::clamp<int32_t>(reader.ReadInt(), 0, 0x7F));
    } else if (reader.KeyIs(JSON_KEY_SLOT_HIGH)) {
      s.high = static_cast<uint8_t>(std::clamp<int32_t>(reader.ReadInt(), 0, 0x7F));
    } else if (reader.KeyIs(JSON_KEY_SLOT_SAMPLE)) {
      char name[MAX_INSTRUMENT_FILENAME_LENGTH + 1];
      reader.ReadString(name, sizeof(name));
      SamplePool *pool = SamplePool::GetInstance();
      const uint32_t found = pool->FindSampleIndexByName(etl::string<MAX_INSTRUMENT_FILENAME_LENGTH>(name));
      if (found < static_cast<uint32_t>(pool->GetNameListSize())) {
        s.sample = static_cast<int16_t>(found);
      } else {
        Trace::Error("Rompler sample '%s' not in the pool", name);
      }
    } else if (reader.KeyIs(JSON_KEY_SLOT_GM)) {
      const int entry = reader.ReadInt();
      s.gmEntry = (entry >= 0 && entry < GMBank::entryCount()) ? static_cast<int16_t>(entry) : NoGMEntry;
    } else if (reader.KeyIs(JSON_KEY_SLOT_ROOT)) {
      s.rootNote = static_cast<uint8_t>(std::clamp<int32_t>(reader.ReadInt(), 0, 0x7F));
    } else if (reader.KeyIs(JSON_KEY_SLOT_FINE_TUNE)) {
      s.fineTune = static_cast<int8_t>(std::clamp<int32_t>(reader.ReadInt(), -128, 127));
    } else if (reader.KeyIs(JSON_KEY_SLOT_OFFSET)) {
      s.offset = std::max<int32_t>(0, reader.ReadInt());
    } else if (reader.KeyIs(JSON_KEY_SLOT_LOOP_MODE)) {
      char mode[16];
      reader.ReadString(mode, sizeof(mode));
      for (uint8_t m = 0; m < SILM_LAST; m++) {
        if (!strcmp(mode, SampledLoopModeNames[m])) {
          s.loopMode = m;
        }
      }
    } else if (reader.KeyIs(JSON_KEY_SLOT_LOOP_START)) {
      s.loopStart = std::max<int32_t>(0, reader.ReadInt());
    } else if (reader.KeyIs(JSON_KEY_SLOT_LOOP_END)) {
      s.loopEnd = std::max<int32_t>(0, reader.ReadInt());
    } else if (reader.KeyIs(JSON_KEY_SLOT_ATTACK)) {
      s.attack = static_cast<uint8_t>(std::clamp<int32_t>(reader.ReadInt(), 0, 0xFF));
    } else if (reader.KeyIs(JSON_KEY_SLOT_DECAY)) {
      s.decay = static_cast<uint8_t>(std::clamp<int32_t>(reader.ReadInt(), 0, 0xFF));
    } else if (reader.KeyIs(JSON_KEY_SLOT_SUSTAIN)) {
      s.sustain = static_cast<uint8_t>(std::clamp<int32_t>(reader.ReadInt(), 0, 0xFF));
    } else if (reader.KeyIs(JSON_KEY_SLOT_RELEASE)) {
      s.release = static_cast<uint8_t>(std::clamp<int32_t>(reader.ReadInt(), 0, 0xFF));
    } else if (reader.KeyIs(JSON_KEY_SLOT_VOLUME)) {
      s.volume = static_cast<uint8_t>(std::clamp<int32_t>(reader.ReadInt(), 0, 0xFF));
    } else {
      reader.Skip();
    }
  }
  // a range needs both ends
  if (!s.hasRange() || s.high > 0x7F) {
    s.low = s.high = NoNote;
  }
  if (index >= 0 && index < SlotCount && !reader.HadError()) {
    slots_[index] = s;
  }
}

bool RomplerInstrument::RestoreKey(JsonReader &reader) {
  if (reader.KeyIs(JSON_KEY_PRESET)) {
    const int preset = reader.ReadInt();
    preset_ = (preset >= 0 && preset < GMBank::presetCount()) ? static_cast<int16_t>(preset) : NO_GM_INSTRUMENT;
    return true;
  }
  if (reader.KeyIs(JSON_KEY_READ_ONLY)) {
    readOnly_ = reader.ReadBool();
    return true;
  }
  if (reader.KeyIs(JSON_KEY_SLOTS)) {
    if (!reader.BeginArray()) {
      return true;
    }
    while (reader.NextElement()) {
      restoreSlot(reader);
    }
    return true;
  }
  return I_Instrument::RestoreKey(reader);
}

void RomplerInstrument::RestoreFinished() {
  I_Instrument::RestoreFinished();

  // a "rompler" from before the split that played a GM instrument: that preset as it is
  if (legacyGMInstrument_ != NO_GM_INSTRUMENT && !HasData()) {
    ApplyPreset(legacyGMInstrument_, true);
  }
  legacyGMInstrument_ = NO_GM_INSTRUMENT;

  if (preset_ < 0) {
    readOnly_ = false;
  }
  if (readOnly_) {
    for (auto &slot : slots_) {
      slot.clear();
    }
  }
  sanitizeRanges();
  changed();
}

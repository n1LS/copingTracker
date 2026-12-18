/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#pragma once

#include "Application/Instruments/GMBank.h"
#include "Application/Instruments/SampledInstrument.h"
#include "Externals/etl/include/etl/array.h"
#include <cstddef>
#include <cstdint>

// One sample of the Rompler and the notes it plays. The sample is either one of the sample pool or a sample entry of
// the GM bank, which is only referenced: nothing is copied out of the flash.
// (!) packed, everything 4 bytes wide sits on a 4-byte boundary, the static_asserts below check it
#pragma pack(push, 1)
typedef struct rompler_slot_t {
  int32_t offset;    // first frame played (0 for a GM bank sample)
  int32_t loopStart; // loop start frame
  int32_t loopEnd;   // loop end frame
  int16_t sample;    // sample pool index, NO_SAMPLE for none
  int16_t gmEntry;   // GM bank sample entry, -1 for none
  uint8_t low;       // lowest note played, 0xFF: the slot has no notes
  uint8_t high;      // highest note played
  uint8_t rootNote;  // note that plays the sample at its own rate
  int8_t fineTune;   // signed, as SampleEntry::fineTune (0x80 is one semitone)
  uint8_t loopMode;  // SampleInstrumentLoopMode
  uint8_t attack;    // envelope, 0..255
  uint8_t decay;
  uint8_t sustain;
  uint8_t release;
  uint8_t volume; // 0..255, as SampleEntry::volume

  uint8_t alignmentSentinel[2]; // pads the size to a multiple of 4

  // has a sample to play
  inline bool used() const {
    return sample >= 0 || gmEntry >= 0;
  }
  // has notes assigned
  inline bool hasRange() const {
    return low <= 0x7F;
  }
  // nothing assigned, the defaults of a new slot
  inline void clear() {
    offset = loopStart = loopEnd = 0;
    sample = -1;
    gmEntry = -1;
    low = high = 0xFF;
    rootNote = 60;
    fineTune = 0;
    loopMode = SILM_ONESHOT;
    attack = 0;
    decay = 0;
    sustain = 0xFF;
    release = 0;
    volume = 0xFF;
    alignmentSentinel[0] = alignmentSentinel[1] = 0;
  }
  // nothing that differs from a cleared slot
  inline bool isEmpty() const {
    return !used() && !hasRange();
  }
} rompler_slot_t;
#pragma pack(pop)

static_assert((sizeof(rompler_slot_t) % 4) == 0, "rompler_slot_t size must be multiple of 4");
static_assert(offsetof(rompler_slot_t, sample) % 2 == 0, "rompler_slot_t: sample must be 2-byte aligned");

class RomplerInstrument;

// Hooks the slots of the Rompler into the variable handling like the slice points of the Slicer: reset, "is modified"
// and clone cover the slots (and the preset). Not persisted, the instrument saves them as "slots".
class RomplerSlotsVariable : public Variable {
public:
  explicit RomplerSlotsVariable(RomplerInstrument &instrument);
  virtual void CopyFrom(Variable &other) override;
  virtual void Reset() override;
  virtual bool IsModified() override;
  virtual bool IsPersistent() override {
    return false;
  }

private:
  RomplerInstrument &instrument_;
};

// Up to 8 samples, each one playing a range of notes. The ranges do not overlap and go up with the slot index, a note
// outside all of them is silent. A GM preset either fills the slots with its samples (when they fit) or, read-only,
// is played as it is. The playback comes from SampledInstrument.
class RomplerInstrument : public SampledInstrument {
  friend class RomplerSlotsVariable;

public:
  static constexpr uint8_t SlotCount = 8;
  static constexpr uint8_t NoNote = 0xFF;
  static constexpr int16_t NoGMEntry = -1;

  RomplerInstrument();
  virtual ~RomplerInstrument() {};

  virtual InstrumentType GetType() override {
    return IT_ROMPLER;
  }

  etl::ivector<Variable *> *Variables() override {
    return &variables_;
  }

  // I_Instrument implementation
  virtual bool IsInitialized() override;
  virtual bool IsEmpty() override;
  virtual bool IsTransposable() override;
  virtual void Purge() override;
  virtual etl::string<MAX_INSTRUMENT_NAME_LENGTH> GetDisplayName() override;

  virtual int PersistenceFormat() override {
    // 2: the multi sample Rompler, a "rompler" without it is one from before the Slicer / Rompler split
    return 2;
  }
  virtual void SaveContent(JsonWriter &writer) override;
  virtual bool RestoreKey(JsonReader &reader) override;
  virtual void RestoreFinished() override;

  // SampledInstrument
  virtual bool UsesSample(int index) override;
  virtual void OnSampleRemoved(int removedIndex) override;

  // slots ---------------------------------------------------------------------

  const rompler_slot_t &GetSlot(uint8_t slot) const;
  bool IsSlotUsed(uint8_t slot) const;
  // anything that differs from a new instrument (slots or a preset)
  bool HasData() const;
  // plays a GM preset as it is, the slots are empty and can't be edited
  bool IsReadOnly() const {
    return readOnly_;
  }
  // the GM preset that is played (read-only) or that the slots were filled with, -1 for none
  int GetPreset() const {
    return preset_;
  }
  // the slot that plays a note, -1 for none (always -1 when read-only)
  int SlotForNote(uint8_t note) const;

  // Replaces the settings of a slot. The offsets are kept inside the sample, and when the notes overlap the ones of
  // other slots or are out of order these are moved out of the way (the edited slot wins). False when read-only.
  bool UpdateSlot(uint8_t slot, const rompler_slot_t &settings);
  // Puts a sample of the pool into a slot: the offsets span the sample, an unused slot gets the default settings and
  // the free notes next to it. Leaves the read-only mode.
  bool AssignSampleToSlot(uint8_t slot, int sampleIndex);
  void ClearSlot(uint8_t slot);
  // clears all slots and the preset, leaves the read-only mode
  void ClearAllSlots();

  // Loads a GM preset: its runs of notes go into the slots when they fit, otherwise (or when forced) the preset is
  // played read-only. The slots that were set are cleared.
  bool ApplyPreset(int preset, bool forceReadOnly = false);
  // the number of runs of notes (one sample each) of a GM preset, more than SlotCount can only be played read-only
  static int PresetRunCount(int preset);

  // what a slot plays, for the views: nullptr / 0 when it plays nothing
  const int16_t *SlotBuffer(uint8_t slot) const;
  int32_t SlotLength(uint8_t slot) const;
  uint8_t SlotChannelCount(uint8_t slot) const;
  int32_t SlotSampleRate(uint8_t slot) const;
  // the name of the sample of a slot ("" for none)
  void SlotSampleName(uint8_t slot, char *buffer, size_t size) const;

protected:
  virtual bool hasSource() override;
  virtual bool resolveZone(uint8_t note, sampled_zone_t &zone) override;

private:
  // a slot that plays a GM bank sample entry
  static void slotFromEntry(int entryIndex, uint8_t low, uint8_t high, rompler_slot_t &slot);
  bool zoneFromSlot(const rompler_slot_t &slot, sampled_zone_t &zone) const;
  // the offsets inside the sample, the loop mode valid
  void clampOffsets(uint8_t slot);
  // moves the notes of the other slots out of the way of the notes of a slot
  void clampNeighbours(uint8_t slot);
  // makes the notes of the slots ascending and disjoint again (after restoring)
  void sanitizeRanges();
  void restoreSlot(JsonReader &reader);
  void changed();

  etl::array<rompler_slot_t, SlotCount> slots_;
  int16_t preset_;
  bool readOnly_;

  // pitch in semitones, the notes pick the slots unchanged
  Variable transpose_;

  RomplerSlotsVariable slotsVar_;
  // base variables (5) + slots + transpose
  etl::vector<Variable *, 7> variables_;
};

// the instrument as a Rompler, nullptr for the other types
static inline RomplerInstrument *AsRompler(I_Instrument *instrument) {
  return (instrument && instrument->GetType() == IT_ROMPLER) ? static_cast<RomplerInstrument *>(instrument) : nullptr;
}

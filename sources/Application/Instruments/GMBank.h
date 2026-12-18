/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#pragma once

#include <stdint.h>

struct SampleEntry {
  uint32_t pcmOffset;
  uint32_t length;
  uint32_t loopStart;
  uint32_t loopEnd;

  uint8_t rootNote;
  int8_t fineTune;

  uint16_t flags;

  uint8_t volume;

  // Plain ADSR envelope (SF2 DAHDSR with delay/hold folded away).
  // attack, decay, release: 0-255 LUT indices for envelope coefficients
  // sustain: 0-255 sustain level (255 = full volume, 0 = silent)
  uint8_t attack;
  uint8_t decay;
  uint8_t sustain;
  uint8_t release;
};

struct PresetInfo {
  const char *name;
  uint16_t instrumentIndex;
  uint8_t bank;
  uint8_t preset;
  uint8_t attack;
  uint8_t decay;
  uint8_t sustain;
  uint8_t release;
};

// A named group of consecutive presets (e.g. "Piano"), in the order they are listed
struct PresetCategory {
  const char *name;
  uint16_t first;
  uint16_t count;
};

// A run of notes of a preset that play the same sample entry
struct GMNoteRun {
  uint8_t low;
  uint8_t high;
  uint16_t entry; // index of the SampleEntry
};

class GMBank {

public:
  static bool sampleForNote(uint16_t instrument, uint8_t note, uint8_t velocity, const SampleEntry **entry);
  static const char *nameForPreset(int index);

  // the number of presets (instruments) and sample entries in the bank
  static int presetCount();
  static int entryCount();

  // the preset categories, together they cover all presets in ascending order
  static int categoryCount();
  static const PresetCategory *category(int index);

  // the sample entry of an index, nullptr when out of range
  static const SampleEntry *entry(int index);
  // the index of the entry a note of a preset plays, -1 for none
  static int entryIndexForNote(uint16_t instrument, uint8_t note);
  // the first frame of an entry in the flash resident PCM data (mono, 22050 Hz)
  static const int16_t *pcm(const SampleEntry *entry);
  static constexpr int kSampleRate = 22050;

  // Fills up to capacity runs of a preset in ascending note order, returns how many runs it has (may be more than
  // capacity)
  static int runsForPreset(uint16_t instrument, GMNoteRun *runs, int capacity);
};

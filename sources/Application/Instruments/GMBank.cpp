/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "GMBank.h"
#include "GMBank_data.generated.h"

bool GMBank::sampleForNote(uint16_t instrument, uint8_t note, uint8_t velocity, const SampleEntry **entry) {
  (void)velocity; // velocity is currently unused, but may be used in the future for velocity-layered samples

  if (note >= 128 || instrument >= kGMInstrumentCount) {
    return false;
  }

  const uint16_t sampleIndex = sampleLookup[instrument][note];

  if (sampleIndex == 0xffff) {
    return false;
  }

  *entry = &sampleEntries[sampleIndex];

  return true;
}

const char *GMBank::nameForPreset(int index) {
  return presets[index].name;
}

int GMBank::presetCount() {
  return kGMInstrumentCount;
}

int GMBank::categoryCount() {
  return kGMCategoryCount;
}

const PresetCategory *GMBank::category(int index) {
  if (index < 0 || index >= kGMCategoryCount) {
    return nullptr;
  }
  return &presetCategories[index];
}

int GMBank::entryCount() {
  return kGMSampleEntryCount;
}

const SampleEntry *GMBank::entry(int index) {
  if (index < 0 || index >= kGMSampleEntryCount) {
    return nullptr;
  }
  return &sampleEntries[index];
}

int GMBank::entryIndexForNote(uint16_t instrument, uint8_t note) {
  if (note >= 128 || instrument >= kGMInstrumentCount) {
    return -1;
  }
  const uint16_t sampleIndex = sampleLookup[instrument][note];
  return (sampleIndex == 0xffff) ? -1 : sampleIndex;
}

const int16_t *GMBank::pcm(const SampleEntry *entry) {
  return entry ? pcmData + entry->pcmOffset : nullptr;
}

int GMBank::runsForPreset(uint16_t instrument, GMNoteRun *runs, int capacity) {
  if (instrument >= kGMInstrumentCount) {
    return 0;
  }
  int count = 0;
  uint16_t previous = 0xffff;
  for (int note = 0; note < 128; note++) {
    const uint16_t sampleIndex = sampleLookup[instrument][note];
    if (sampleIndex != 0xffff) {
      if (sampleIndex != previous) {
        if (count < capacity) {
          runs[count] = {static_cast<uint8_t>(note), static_cast<uint8_t>(note), sampleIndex};
        }
        count++;
      } else if (count <= capacity) {
        runs[count - 1].high = static_cast<uint8_t>(note);
      }
    }
    previous = sampleIndex;
  }
  return count;
}

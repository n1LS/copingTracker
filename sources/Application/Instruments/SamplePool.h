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

#ifndef _SAMPLE_POOL_H_
#define _SAMPLE_POOL_H_

#include "Application/Model/Song.h"
#include "Application/Persistency/PersistencyService.h"
#include "Foundation/Observable.h"
#include "Foundation/T_Singleton.h"
#include "WavFile.h"
#include <cstdint>

#define MAX_SAMPLES MAX_INSTRUMENT_COUNT

enum SamplePoolEventType { SPET_INSERT, SPET_DELETE };

struct SamplePoolEvent : public I_ObservableData {
  SamplePoolEventType type_;
  int index_;
};

// Forward declaration for callback
class InstrumentBank;

// Callback type for sample removal notification
using SampleRemovedCallback = void (*)(int removedIndex);

class SamplePool : public T_Factory<SamplePool>, public Observable {
public:
  void Load(const char *projectName);
  SamplePool();
  virtual void Reset() = 0;
  virtual ~SamplePool();
  SoundSource *GetSource(uint32_t i);
  char **GetNameList();
  int GetNameListSize();
  uint32_t FindSampleIndexByName(const etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &name);
  int ImportSample(const char *name, const char *projectName);
  void PurgeSample(int i, const char *projectName);
  bool RemoveSample(const char *name, const char *projectName);
  virtual bool CheckSampleFits(int sampleSize) = 0;
  virtual uint32_t GetAvailableSampleStorageSpace() = 0;
  virtual uint32_t GetTotalSampleStorageSpace() = 0;
  virtual bool unloadSample(uint32_t i) = 0;
  virtual void DefragmentAfterRemove(int removedIndex);
  int8_t ReloadSample(uint8_t index, const char *name);

  // Set callback for sample removal notifications
  static void SetSampleRemovedCallback(SampleRemovedCallback callback);

protected:
  virtual void updateStatus(uint32_t current, uint32_t total, const char *message);
  virtual bool loadSample(const char *name) = 0;
  bool loadSoundFont(const char *path);
  uint32_t count_;
  char nameStore_[MAX_SAMPLES][MAX_INSTRUMENT_FILENAME_LENGTH + 1];
  char *names_[MAX_SAMPLES];
  WavFile wav_[MAX_SAMPLES];
  void swapEntries(int src, int dst);

  uint32_t importCount;
  uint32_t importIndex;
  const char *importName;

private:
  etl::vector<I_Observer *, MAX_INSTRUMENT_COUNT> observers_;
};

#endif

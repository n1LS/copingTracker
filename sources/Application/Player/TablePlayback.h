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

#ifndef _TABLE_PLAYBACK_H_
#define _TABLE_PLAYBACK_H_

#include "Application/Model/Groove.h"
#include "Application/Model/Song.h"
#include "Application/Model/Table.h"

class CommandGate;
class I_Instrument;

class TablePlayerChange {
public:
  int timeToLive_;
  int instrRetrigger_;
};

struct TablePlayback {
public:
  void Init(int i);
  void ProcessStep(TablePlayerChange &tpc);
  bool ProcessLocalCommand(int row, const Table &table, TablePlayerChange &tpc);
  void Start(I_Instrument *, Table &, bool automated);
  void Stop();
  int GetPlaybackPosition(int channel);
  Table *GetTable();
  bool GetAutomation();

  static void Reset();
  static TablePlayback &GetTablePlayback(int channel);
  static TablePlayback &GetAutomationPlayback(int channel);

private:
  // runs the command of the column if it is a register command (false: it is not)
  bool RunRegisterCommand(int column, CommandGate &gate);

  Table *table_;
  int position_[TABLE_COLUMNS];
  int previous_[TABLE_COLUMNS];
  bool hopped_[TABLE_COLUMNS];
  I_Instrument *instrument_;
  int channel_;
  bool automated_;
  uint8_t hopCount_[TABLE_STEPS][TABLE_COLUMNS];
  ChannelGroove groove_;

  static TablePlayback playback_[SONG_CHANNEL_COUNT];
  static TablePlayback automationPlayback_[SONG_CHANNEL_COUNT];
};

class TableSaveState {
public:
  void Reset();
  uint8_t hopCount_[TABLE_STEPS][TABLE_COLUMNS];
  int position_[TABLE_COLUMNS];
  ChannelGroove groove_;
};

#endif

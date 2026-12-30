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

#ifndef _TABLE_H_

#define _TABLE_H_

#include "Application/Model/UndoJournal.h"
#include "Application/Persistency/Persistent.h"
#include "Foundation/T_Singleton.h"
#include "Foundation/Types/Types.h"
#include <stdint.h>

#define TABLE_COUNT 0x60
#define TABLE_STEPS 16
#define TABLE_COLUMNS 3
// the first table a new flow table of the song view is looked for at (the tables before it were there first, a new
// flow table takes one of the 64 added ones while there is one free)
#define FLOW_TABLE_START 0x20

#define NO_MORE_TABLE (TABLE_COUNT + 10)

// The command byte of a TableStep holds the command in the low 7 bits (the commands are 0..63). The top bit is the
// flag of the flow track: 0 = before, 1 = after. Everything that wants the command alone goes through getCmd.
#define TABLE_CMD_MASK 0x7F
#define TABLE_CMD_AFTER 0x80

struct TableStep {
  uint16_t param1;
  uint16_t param2;
  uint16_t param3;
  uint8_t cmd1;
  uint8_t cmd2;
  uint8_t cmd3;
};

class Table {
public:
  Table();
  void Reset();
  bool IsEmpty();
  void Copy(const Table &other);

  inline Token getCmd(int step, int col) const {
    switch (col) {
      case 0:
        return Token::enum_type(steps_[step].cmd1 & TABLE_CMD_MASK);
      case 1:
        return Token::enum_type(steps_[step].cmd2 & TABLE_CMD_MASK);
      default:
        return Token::enum_type(steps_[step].cmd3 & TABLE_CMD_MASK);
    }
  }

  // the flow flag of a column: false = before, true = after
  inline bool isAfter(int step, int col) const {
    switch (col) {
      case 0:
        return (steps_[step].cmd1 & TABLE_CMD_AFTER) != 0;
      case 1:
        return (steps_[step].cmd2 & TABLE_CMD_AFTER) != 0;
      default:
        return (steps_[step].cmd3 & TABLE_CMD_AFTER) != 0;
    }
  }

  inline uint16_t getParam(int step, int col) const {
    switch (col) {
      case 0:
        return steps_[step].param1;
      case 1:
        return steps_[step].param2;
      default:
        return steps_[step].param3;
    }
  }

  // The steps. Everything that changes one goes through EditStep, it records the bytes in the undo history before it
  // hands out the memory (call it right before the change, not to look).
  const TableStep &Step(int step) const {
    return steps_[step];
  }
  TableStep &EditStep(int step) {
    UndoJournal::RecordChange(&steps_[step], sizeof(TableStep));
    return steps_[step];
  }

private:
  friend class TableHolder; // saves and loads the steps as they are

  TableStep steps_[TABLE_STEPS];
};

class TableHolder : public T_Singleton<TableHolder>, Persistent {
public:
  TableHolder();
  void Reset();
  Table &GetTable(int table);
  void SetUsed(int table);
  // what has something in it is in use
  void RebuildAllocation();
  // the first free table from start on (wraps around to the ones before it), NO_MORE_TABLE when there is none
  int GetNext(int start = 0);
  // a copy of the table in the first free table from start on, NO_MORE_TABLE when there is none
  int Clone(int table, int start = 0);
  virtual void SaveContent(JsonWriter &writer);
  virtual void RestoreContent(JsonReader &reader);

private:
  Table table_[TABLE_COUNT];
  bool allocation_[TABLE_COUNT];
};

#endif

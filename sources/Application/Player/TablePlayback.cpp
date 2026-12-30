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

#include "TablePlayback.h"
#include "Application/Instruments/CommandList.h"
#include "Application/Instruments/I_Instrument.h"
#include "Application/Mixer/MixerService.h"
#include "Application/Player/Registers.h"
#include "Application/Player/SyncMaster.h"

TablePlayback TablePlayback::playback_[SONG_CHANNEL_COUNT];
TablePlayback TablePlayback::automationPlayback_[SONG_CHANNEL_COUNT];

void TableSaveState::Reset() {
  position_[0] = 0;
  position_[1] = 0;
  position_[2] = 0;
  groove_.groove_ = -1;
  groove_.position_ = 0;
  groove_.ticks_ = 0;
  for (int i = 0; i < TABLE_STEPS; i++) {
    hopCount_[i][0] = 0;
    hopCount_[i][1] = 0;
    hopCount_[i][2] = 0;
  };
}

void TablePlayback::Reset() {
  for (int i = 0; i < SONG_CHANNEL_COUNT; i++) {
    playback_[i].Init(i);
    automationPlayback_[i].Init(i);
  }
}

TablePlayback &TablePlayback::GetTablePlayback(int channel) {
  NAssert((channel >= 0) && (channel < SONG_CHANNEL_COUNT));
  return playback_[channel];
}

TablePlayback &TablePlayback::GetAutomationPlayback(int channel) {
  NAssert((channel >= 0) && (channel < SONG_CHANNEL_COUNT));
  return automationPlayback_[channel];
}

void TablePlayback::Init(int channel) {
  channel_ = channel;
  table_ = 0;
  position_[0] = 0;
  position_[1] = 0;
  position_[2] = 0;
  previous_[0] = -1;
  previous_[1] = -1;
  previous_[2] = -1;

  hopped_[0] = false;
  hopped_[1] = false;
  hopped_[2] = false;

  for (int i = 0; i < TABLE_STEPS; i++) {
    hopCount_[i][0] = 0;
    hopCount_[i][1] = 0;
    hopCount_[i][2] = 0;
  };
  instrument_ = 0;
  groove_.groove_ = -1;
  groove_.position_ = 0;
  groove_.ticks_ = 0;

  automated_ = false;
}

void TablePlayback::Start(I_Instrument *i, Table &table, bool automated) {
  if ((!automated) || (automated_ != automated) || (i != instrument_) || (table_ == 0)) {
    instrument_ = i;
    position_[0] = 0;
    position_[1] = 0;
    position_[2] = 0;
    previous_[0] = -1;
    previous_[1] = -1;
    previous_[2] = -1;

    hopped_[0] = false;
    hopped_[1] = false;
    hopped_[2] = false;

    for (int i = 0; i < TABLE_STEPS; i++) {
      hopCount_[i][0] = 0;
      hopCount_[i][1] = 0;
      hopCount_[i][2] = 0;
    };
    groove_.groove_ = -1;
    groove_.position_ = 0;
    groove_.ticks_ = 0;

    automated_ = automated;
  }
  table_ = &table;
}

void TablePlayback::Stop() {
  table_ = 0;
  position_[0] = 0;
  position_[1] = 0;
  position_[2] = 0;
  previous_[0] = -1;
  previous_[1] = -1;
  previous_[2] = -1;

  hopped_[0] = false;
  hopped_[1] = false;
  hopped_[2] = false;
}

int TablePlayback::GetPlaybackPosition(int i) {
  return previous_[i];
}

Table *TablePlayback::GetTable() {
  return table_;
}

bool TablePlayback::GetAutomation() {
  return automated_;
}

bool TablePlayback::ProcessLocalCommand(int row, const Table &table, TablePlayerChange &tpc) {

  bool hopped = false;

  Token command = table.getCmd(position_[row], row);
  uint16_t param = table.getParam(position_[row], row);

  // First process any positional command

  switch (command) {
    case Token::InstrumentCommandHop:
      {
        int count = param >> 8;
        if (hopCount_[position_[row]][row] == 0) {
          hopCount_[position_[row]][row] = count;
        } else {
          hopCount_[position_[row]][row]--;
        };
        if ((hopCount_[position_[row]][row] != 0) || (count == 0)) {
          position_[row] = param & 0xF;
          hopped = true;
        } else {
          position_[row] = (position_[row] + 1) % 16;
          hopped = true;
        };
        break;
      }
  }

  // Update values if needed

  if (hopped) {
    command = table.getCmd(position_[row], row);
    param = table.getParam(position_[row], row);
  }

  // Now process local command on possibly hopped row

  switch (command) {
    case Token::InstrumentCommandKill:
      tpc.timeToLive_ = (param & 0xFF) + 1;
      break;
    case Token::InstrumentCommandInstrumentRetrigger:
      tpc.instrRetrigger_ = (param & 0xFF);
      break;
    case Token::InstrumentCommandGroove:
      param = param & 0x1F;
      groove_.groove_ = (unsigned char)param;
      groove_.position_ = 0;
      groove_.ticks_ = 0;
      break;
    case Token::InstrumentCommandStop:
      Stop();
      break;
    case Token::InstrumentCommandTapeSlowdown:
      {
        int rampFrames = int((param >> 8) * SyncMaster::GetInstance()->GetPlaySampleCount());
        MixerService::GetInstance()->GetAudioOut()->GetTapeSpeed().Set(param & 0xFF, rampFrames);
        break;
      }
  }
  return hopped;
}

bool TablePlayback::RunRegisterCommand(int column, CommandGate &gate) {
  // the row the column is on now, a hop has already moved it
  const int row = position_[column];

  bool ran[TABLE_COLUMNS];
  for (int k = 0; k < TABLE_COLUMNS; k++) {
    ran[k] = gate.Runs(k);
  }

  // every channel has its own register bank, after the one of the flow track
  if (!gate.RunRegisterCommand(column, table_->getCmd(row, column), table_->getParam(row, column), channel_ + 1)) {
    return false;
  }

  // a conditional only reaches the columns that are on its own row
  for (int k = column + 1; k < TABLE_COLUMNS; k++) {
    if (ran[k] && position_[k] != row) {
      gate.Unskip(k);
    }
  }
  return true;
}

void TablePlayback::ProcessStep(TablePlayerChange &tpc) {

  Groove *gs = Groove::GetInstance();

  if (table_ != 0) {
    if (instrument_) {

      // See if groove tells us we need to process a step

      if (groove_.ticks_ == 0) {

        // If automated, restore state

        if (automated_ && instrument_->HasTableState()) {
          TableSaveState state;
          instrument_->GetTableState(state);
          memcpy(hopCount_, state.hopCount_, sizeof(uint8_t) * TABLE_STEPS * TABLE_COLUMNS);
          memcpy(position_, state.position_, sizeof(int) * TABLE_COLUMNS);
          groove_ = state.groove_;
        }

        // Go through the columns from left to right. A conditional decides which of the later columns run, a column
        // that does not run does nothing: no hop, no local command, nothing for the instrument. The local and the
        // register commands run here, the instrument commands follow once all columns are done.
        CommandGate gate;
        bool forInstrument[TABLE_COLUMNS];

        for (int n = 0; n < TABLE_COLUMNS; n++) {
          forInstrument[n] = gate.Runs(n);
          hopped_[n] = false;
          if (!gate.Runs(n)) {
            continue;
          }

          // try local processing for if it changes current table or position
          hopped_[n] = ProcessLocalCommand(n, *table_, tpc);
          // the stop command can actually null table_ so we need to check and abort if that happens
          if (table_ == nullptr)
            return;

          // KIL is the countdown of the player alone, an instrument would cut the note right away
          if (RunRegisterCommand(n, gate) || table_->getCmd(position_[n], n) == Token::InstrumentCommandKill) {
            forInstrument[n] = false;
          }
        }

        for (int n = 0; n < TABLE_COLUMNS; n++) {
          if (forInstrument[n]) {
            instrument_->ProcessCommand(channel_, table_->getCmd(position_[n], n), table_->getParam(position_[n], n));
          }
        }

        previous_[0] = position_[0];
        previous_[1] = position_[1];
        previous_[2] = position_[2];
      }

      // if groove's end reached, update position

      if (gs->UpdateGroove(groove_, true)) {

        if ((table_->getCmd(position_[0], 0) != Token::InstrumentCommandHop) || (!hopped_[0])) {
          position_[0] = (position_[0] + 1) % 16;
        }
        if ((table_->getCmd(position_[1], 1) != Token::InstrumentCommandHop) || (!hopped_[1])) {
          position_[1] = (position_[1] + 1) % 16;
        }
        if ((table_->getCmd(position_[2], 2) != Token::InstrumentCommandHop) || (!hopped_[2])) {
          position_[2] = (position_[2] + 1) % 16;
        }

        hopped_[0] = false;
        hopped_[1] = false;
        hopped_[2] = false;

        if (automated_ && instrument_->HasTableState()) {
          TableSaveState state;
          memcpy(state.hopCount_, hopCount_, sizeof(uint8_t) * TABLE_STEPS * TABLE_COLUMNS);
          memcpy(state.position_, position_, sizeof(int) * TABLE_COLUMNS);
          state.groove_ = groove_;
          instrument_->SetTableState(state);
        }
      }
    }
  }
}

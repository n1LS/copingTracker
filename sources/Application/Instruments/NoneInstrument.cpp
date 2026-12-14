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

#include "NoneInstrument.h"
#include "Application/Persistency/PersistenceConstants.h"
#include "Externals/etl/include/etl/string.h"

NoneInstrument::NoneInstrument() : I_Instrument(&variables_) {
  InsertBaseVariables();
}

NoneInstrument::~NoneInstrument() {
}

bool NoneInstrument::Init() {
  return true;
}

void NoneInstrument::OnStart() {
}

void NoneInstrument::InitVoice(int channel) {
  voices_[channel].none.init();
}

bool NoneInstrument::Start(int channel, unsigned char note, uint8_t volume, bool retrigger) {
  return true;
}

void NoneInstrument::Stop(int channel) {
}

bool NoneInstrument::Render(int channel, fixed *buffer, int size, bool updateTick) {
  return false;
}

bool NoneInstrument::IsInitialized() {
  return true; // Always initialised
}

bool NoneInstrument::SupportsCommand(Token token) {
  switch (token) {
    case Token::InstrumentCommandNone:
    case Token::InstrumentCommandSetInstrumentParameter:
      return true;
    default:
      return false;
  }
}

void NoneInstrument::ProcessCommand(int channel, Token token, uint16_t value) {
  if (token == Token::InstrumentCommandSetInstrumentParameter) {
    SetBaseParameter(channel, value >> 8, value & 0xFF);
  }
}

int NoneInstrument::GetTable() {
  return 0;
}

bool NoneInstrument::GetTableAutomation() {
  return false;
}

void NoneInstrument::GetTableState(TableSaveState &state) {
}

void NoneInstrument::SetTableState(TableSaveState &state) {
}
